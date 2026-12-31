# Security

Please report security problems privately with the **Report a vulnerability** button in the Security tab
of this repository, not in a public issue.

LagTrace has no login and no encryption. By default the server only accepts connections from the same
computer. Use `--bind 0.0.0.0` only on a network you trust, and never open its ports to the internet.
