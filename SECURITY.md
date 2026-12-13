# Security

## Invariants (enforced in code)
- Sandbox, Site Isolation, certificate verification are never disabled.
  `common/security_flags.cc` makes the browser exit if launched with a switch
  that weakens them; covered by `velocity_unittests`.
- Permissions: no PermissionControllerDelegate yet ⇒ all permission requests
  are denied. Prompts arrive in Phase 4.
- Omnibox never opens `file:` or `javascript:` URLs from typed input.
- No custom Mojo interfaces exist yet. Every future one is listed here with
  its trust boundary and review status.

## Reporting
Open a private security advisory on the GitHub repository.

## Chromium updates
Track Linux Stable (chromiumdash) and Chrome Releases security posts; bump
`CHROMIUM_VERSION` within 7 days of a stable security release. Custom patches
to Chromium: none (goal: zero).
