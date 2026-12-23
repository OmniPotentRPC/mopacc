# Security Policy

## Supported versions

| Version | Supported |
| ------- | --------- |
| Newest `vX.Y.Z` tag on `main` | Yes |
| Older versions | No; please upgrade to the newest tag |

## Reporting a vulnerability

Please do not open a public GitHub issue for a vulnerability that has no fix.

1. Email the maintainer, Rohit Goswami, at rgoswami@ieee.org, or
2. use GitHub's private vulnerability reporting if it is enabled for this
   repository.

Include the affected tag or commit, the platform, the OpenMOPAC version, and a
small reproducer.

## Security boundary

`mopacc` runs OpenMOPAC inside the calling process. It checks the sizes and the
values of a parameter blob, but the arrays and their lengths come from the
caller and have to be right.
