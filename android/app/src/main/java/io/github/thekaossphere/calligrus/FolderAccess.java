package io.github.thekaossphere.calligrus;

import android.content.ContentResolver;
import android.content.Intent;
import android.content.UriPermission;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.util.Log;
import android.widget.Toast;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Pictures next to a document (spec 35): the app has only a private copy of the document, so the user can grant its
 * folder (ACTION_OPEN_DOCUMENT_TREE), and the pictures are found there with DocumentsContract queries, all on one
 * worker thread. The pure path logic is native (folder_access.cpp); the list of granted trees is native code's too.
 */
final class FolderAccess {
    // The answers (folder_pictures.cpp).
    private static final int FOUND = 0, MISSING = 1, NEED_ACCESS = 2, NEVER = 3;

    private static native void nativePicture(int serial, byte[] copy, byte[] src, int answer, byte[] file);
    private static native void nativeTreeGranted(byte[] uri);
    private static native void nativeTreeLost(byte[] uri);
    private static native byte[] nativeResolve(byte[] src, int depth);
    private static native byte[] nativePathInTree(byte[] docId, byte[] treeId);

    private static final String TAG = "calligrus";
    private static final String EXTERNAL = "com.android.externalstorage.documents";
    // The search by name (providers whose document IDs say nothing about folders) gives up past these.
    private static final int SEARCH_DEPTH = 6, SEARCH_FOLDERS = 300;

    private static final ExecutorService worker = Executors.newSingleThreadExecutor(r -> new Thread(r, "calligrus-folder"));

    private static final class Child {
        String id, name;
        boolean folder;
        long size;  // -1: not told
    }

    private final MainActivity activity;

    FolderAccess(MainActivity activity) {
        this.activity = activity;
    }

    private ContentResolver resolver() {
        return activity.getContentResolver();
    }

    private static byte[] utf8(String s) {
        return s.getBytes(StandardCharsets.UTF_8);
    }

    private Uri source(String copy) {
        synchronized (activity.sourcesLock) {
            String s = activity.sources().getString("p:" + copy, null);
            return s == null ? null : Uri.parse(s);
        }
    }

    private boolean holds(Uri tree) {
        for (UriPermission p : resolver().getPersistedUriPermissions()) {
            if (p.getUri().equals(tree) && p.isReadPermission()) return true;
        }
        return false;
    }

    /** The picker, opened in the document's folder where its URI tells which that is. */
    Intent pickIntent(String copy) {
        activity.sources().edit().putString("pick", copy).apply();  // (kept if the process dies while the picker is up)
        Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        pick.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        Uri src = source(copy);
        if (src != null && DocumentsContract.isDocumentUri(activity, src)) {
            Uri at = src;
            if (EXTERNAL.equals(src.getAuthority())) {
                String id = DocumentsContract.getDocumentId(src);
                int slash = id.lastIndexOf('/'), colon = id.indexOf(':');
                String parent = slash > colon ? id.substring(0, slash) : id.substring(0, colon + 1);
                at = DocumentsContract.buildDocumentUri(EXTERNAL, parent);
            }
            pick.putExtra(DocumentsContract.EXTRA_INITIAL_URI, at);
        }
        return pick;
    }

    /** The folder picker's answer: keep the folder if the document is in it. */
    void picked(final Uri tree) {
        final boolean held = holds(tree);
        try {
            resolver().takePersistableUriPermission(tree, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException | UnsupportedOperationException e) {
            Toast.makeText(activity, "Cannot keep access to that folder", Toast.LENGTH_SHORT).show();
            return;
        }
        final String copy = activity.sources().getString("pick", "");
        worker.execute(() -> {
            Uri src = source(copy);
            if (src != null && match(src, copy, tree, new HashMap<>()) != null) {
                Log.i(TAG, "granted the folder " + tree);
                nativeTreeGranted(utf8(tree.toString()));
                return;
            }
            if (!held) release(tree);
            activity.runOnUiThread(() -> Toast.makeText(activity, "That folder doesn't contain this document", Toast.LENGTH_SHORT).show());
        });
    }

    private void release(Uri tree) {
        try {
            resolver().releasePersistableUriPermission(tree, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException | UnsupportedOperationException e) {
            Log.i(TAG, "could not release " + tree + ": " + e.getMessage());
        }
    }

    /** `trees`: one URI per line. */
    void release(final String trees) {
        worker.execute(() -> {
            for (String t : trees.split("\n")) {
                if (!t.isEmpty()) release(Uri.parse(t));
            }
        });
    }

    void resolve(final int serial, final String copy, final String trees, final String srcs) {
        worker.execute(() -> {
            Uri src = source(copy);
            boolean loose = activity.sources().getBoolean("x:" + copy, false);
            Uri tree = null;
            List<String> chain = null;  // the folders from the tree's root down to the document's
            Map<String, List<Child>> cache = new HashMap<>();  // folder ID -> its children, for this request
            if (src != null) {
                for (String line : trees.split("\n")) {
                    if (line.isEmpty()) continue;
                    Uri t = Uri.parse(line);
                    if (!holds(t)) {
                        nativeTreeLost(utf8(line));
                        continue;
                    }
                    List<String> c = match(src, copy, t, cache);
                    // The highest root wins: "../" then reaches the most.
                    if (c != null && (chain == null || c.size() > chain.size())) {
                        chain = c;
                        tree = t;
                    }
                }
            }
            for (String picture : srcs.split("\n")) {
                if (picture.isEmpty()) continue;
                int answer = src == null || loose ? NEVER : NEED_ACCESS;
                String file = "";
                if (chain != null) {
                    answer = MISSING;
                    try {
                        byte[] r = nativeResolve(utf8(picture), chain.size() - 1);
                        if (r != null) {
                            String[] parts = new String(r, StandardCharsets.UTF_8).split("\n");
                            String[] head = parts[0].split(" ");
                            Child found = walk(tree, chain.get(chain.size() - 1 - Integer.parseInt(head[0])), parts, cache);
                            if (found != null) {
                                file = fetch(tree, found);
                                answer = FOUND;
                            } else if (head[1].equals("1") && !loose) {
                                answer = NEED_ACCESS;  // it is above the granted folder: a larger one may have it
                            }
                        }
                    } catch (IOException | RuntimeException e) {
                        Log.i(TAG, "cannot read " + picture + ": " + e.getMessage());
                    }
                }
                nativePicture(serial, utf8(copy), utf8(picture), answer, utf8(file));
            }
        });
    }

    /** The folder's children (empty when it cannot be listed). */
    private List<Child> children(Uri tree, String folder, Map<String, List<Child>> cache) {
        List<Child> list = cache.get(folder);
        if (list != null) return list;
        list = new ArrayList<>();
        Uri uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, folder);
        String[] columns = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE};
        try (Cursor c = resolver().query(uri, columns, null, null, null)) {
            while (c != null && c.moveToNext()) {
                Child child = new Child();
                child.id = c.getString(0);
                child.name = c.getString(1);
                child.folder = Document.MIME_TYPE_DIR.equals(c.getString(2));
                child.size = c.isNull(3) ? -1 : c.getLong(3);
                if (child.id != null && child.name != null) list.add(child);
            }
        } catch (RuntimeException e) {
            Log.i(TAG, "cannot list a folder of " + tree + ": " + e.getMessage());
        }
        cache.put(folder, list);
        return list;
    }

    private Child child(Uri tree, String folder, String name, boolean wantFolder, Map<String, List<Child>> cache) {
        for (Child c : children(tree, folder, cache)) {
            if (c.folder == wantFolder && c.name.equals(name)) return c;
        }
        return null;
    }

    /** Follows parts[1..] (folder names, then the file's) from `folder`. */
    private Child walk(Uri tree, String folder, String[] parts, Map<String, List<Child>> cache) {
        for (int i = 1; i < parts.length; i++) {
            Child c = child(tree, folder, parts[i], i + 1 < parts.length, cache);
            if (c == null || i + 1 == parts.length) return c;
            folder = c.id;
        }
        return null;
    }

    /**
     * Where the document `src` (copied to `copy`) sits in `tree`: the folder IDs from the tree's root down to its own,
     * or null if it is not there. By document ID for the external storage provider; else the provider's own path; else
     * a search for a file of the same name and the same bytes as the copy.
     */
    private List<String> match(Uri src, String copy, Uri tree, Map<String, List<Child>> cache) {
        try {
            String root = DocumentsContract.getTreeDocumentId(tree);
            if (DocumentsContract.isDocumentUri(activity, src) && src.getAuthority().equals(tree.getAuthority())) {
                String id = DocumentsContract.getDocumentId(src);
                if (EXTERNAL.equals(src.getAuthority())) {
                    byte[] rel = nativePathInTree(utf8(id), utf8(root));
                    if (rel == null) return null;
                    String[] parts = new String(rel, StandardCharsets.UTF_8).split("/");
                    List<String> chain = new ArrayList<>();
                    chain.add(root);
                    for (int i = 0; i + 1 < parts.length; i++) {
                        Child c = child(tree, chain.get(i), parts[i], true, cache);
                        if (c == null) return null;
                        chain.add(c.id);
                    }
                    return chain;
                }
                try {
                    DocumentsContract.Path path =
                            DocumentsContract.findDocumentPath(resolver(), DocumentsContract.buildDocumentUriUsingTree(tree, id));
                    if (path != null) {
                        List<String> ids = path.getPath();
                        int n = ids.size();
                        if (n >= 2 && ids.get(0).equals(root) && ids.get(n - 1).equals(id)) return new ArrayList<>(ids.subList(0, n - 1));
                    }
                } catch (IOException | RuntimeException e) {
                    Log.i(TAG, "no document path from " + tree + ": " + e.getMessage());
                }
            }
            return search(new File(copy), activity.displayName(src), tree, root, cache);
        } catch (IOException | RuntimeException e) {
            Log.i(TAG, "cannot look into " + tree + ": " + e.getMessage());
            return null;
        }
    }

    /** Level by level; a level with exactly one matching file answers, one with several is ambiguous (null). */
    private List<String> search(File copy, String shown, Uri tree, String root, Map<String, List<Child>> cache) throws IOException {
        byte[] bytes;
        try (InputStream in = new FileInputStream(copy)) {
            bytes = readUpTo(in, MainActivity.MAX_BYTES);
        }
        List<List<String>> level = new ArrayList<>();
        level.add(new ArrayList<>(Arrays.asList(root)));
        int folders = 0;
        for (int depth = 0; depth < SEARCH_DEPTH && !level.isEmpty(); depth++) {
            List<List<String>> next = new ArrayList<>();
            List<String> found = null;
            int matches = 0;
            for (List<String> chain : level) {
                if (++folders > SEARCH_FOLDERS) return null;
                for (Child c : children(tree, chain.get(chain.size() - 1), cache)) {
                    if (c.folder) {
                        if (c.name.startsWith(".")) continue;
                        List<String> deeper = new ArrayList<>(chain);
                        deeper.add(c.id);
                        next.add(deeper);
                    } else if ((c.name.equals(shown) || c.name.equals(copy.getName())) && (c.size < 0 || c.size == bytes.length)
                            && sameBytes(DocumentsContract.buildDocumentUriUsingTree(tree, c.id), bytes)) {
                        found = chain;
                        matches++;
                    }
                }
            }
            if (matches > 0) return matches == 1 ? found : null;
            level = next;
        }
        return null;
    }

    private boolean sameBytes(Uri uri, byte[] bytes) {
        try (InputStream in = resolver().openInputStream(uri)) {
            return in != null && Arrays.equals(readUpTo(in, bytes.length), bytes);
        } catch (IOException | RuntimeException e) {
            return false;
        }
    }

    private static byte[] readUpTo(InputStream in, long max) throws IOException {
        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
        byte[] buf = new byte[64 * 1024];
        for (int n; (n = in.read(buf)) > 0; ) {
            if (out.size() + (long) n > max) throw new IOException("file too large");
            out.write(buf, 0, n);
        }
        return out.toByteArray();
    }

    /** Copies a picture into the cache dir for native code (which deletes it once decoded). */
    private String fetch(Uri tree, Child picture) throws IOException {
        if (picture.size > MainActivity.MAX_BYTES) throw new IOException("file too large");
        File dir = new File(activity.getCacheDir(), "folder-pictures");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("no cache folder");
        File file = new File(dir, UUID.randomUUID().toString());
        boolean done = false;
        try (InputStream in = resolver().openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, picture.id))) {
            if (in == null) throw new IOException("no stream");
            try (OutputStream out = new FileOutputStream(file)) {
                byte[] buf = new byte[64 * 1024];
                long total = 0;
                for (int n; (n = in.read(buf)) > 0; ) {
                    total += n;
                    if (total > MainActivity.MAX_BYTES) throw new IOException("file too large");
                    out.write(buf, 0, n);
                }
            }
            done = true;
        } finally {
            if (!done && !file.delete()) Log.i(TAG, "left a partial file " + file);
        }
        return file.getAbsolutePath();
    }
}
