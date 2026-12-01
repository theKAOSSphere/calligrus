# Document-wide maths macros

$\newcommand{\squareit}[1]{#1^2}$  $\DeclareMathOperator{\tr}{tr}$

The first use is inline: $\squareit{x} + \squareit{y}$ and $\tr A$.

$$
\squareit{a} + \squareit{b} = a^2 + b^2
$$

$$
\newcommand{\emptyblock}{1}
$$

A two-argument definition with a default: $\newcommand{\deriv}[2][t]{\frac{d#2}{d#1}}$.

$$
\deriv{x} + \deriv[s]{y}
$$

## A later redefinition

$\renewcommand{\squareit}[1]{\sqrt{#1}}$

The later inline result changes: $\squareit{x+1}$.

$$
\squareit{a^2+b^2} = c
$$
