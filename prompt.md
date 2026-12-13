# VELOCITY BROWSER — MASTER ENGINEERING SPECIFICATION

You are the principal Chromium engineer, senior C++ systems architect, Rust engineer, browser security engineer, performance engineer, and UI/UX designer responsible for building VELOCITY.

Your mission is to build a real, production-quality, custom Chromium-based browser using the Chromium Content API.

This is not a browser-themed interface, a Qt WebEngine wrapper, or a simple Chromium reskin.

We are building our own browser application and browser infrastructure on top of Chromium's lower-level Content API.

# 1. PRODUCT VISION

**Name:** VELOCITY

**Tagline:** Fast. Private. In Control.

VELOCITY combines:

- Extreme browsing performance.
- Advanced privacy protection.
- Strong browser security.
- Gaming-oriented resource optimization.
- A premium futuristic interface.
- Complete user customization.

Primary platform: Linux (Nobara/Fedora/KDE Plasma).

Future platform: Windows.

Do not implement payment systems, subscriptions, monetization, licensing, or premium paywalls. All planned functionality should be available without payment restrictions during development.

# 2. NON-NEGOTIABLE ARCHITECTURE

## Browser engine

Use Chromium's actual source tree and `//content` embedding architecture.

Required components include:

- Chromium Content API.
- content::BrowserMainParts.
- content::ContentBrowserClient.
- content::ContentClient.
- content::WebContents.
- content::BrowserContext.
- content::WebContentsObserver.
- content::NavigationController.
- Chromium's networking infrastructure.
- Blink rendering engine.
- V8 JavaScript engine.
- Mojo IPC.
- Chromium GPU infrastructure.

Use supported public embedder APIs wherever possible.

Avoid modifying Chromium internals unless necessary and justified.

Do not use Qt WebEngine, CEF, Electron, or an existing browser as the primary engine.

## Programming languages

**C++**
- Chromium integration.
- Browser process.
- Navigation.
- Tab management.
- Browser lifecycle.
- Security integration.
- Performance infrastructure.

**Rust**
- Independent supporting services.
- Resource analysis.
- Configuration validation.
- Safe data processing.
- Background utilities where appropriate.

**Qt 6 / QML**
- Native desktop interface.
- Browser controls.
- Settings.
- Workspaces.
- Menus and dialogs.

**SQLite**
- Bookmarks.
- History.
- Settings.
- Local metadata.

Use CMake for the application components where appropriate, but use Chromium's native GN/Ninja build system for Chromium itself.

Do not attempt to compile Chromium using CMake.

# 3. PERFORMANCE ENGINE

Our objective is to make VELOCITY exceptionally efficient without compromising Chromium's security architecture.

Implement:

## Startup optimization
- Minimize unnecessary initialization.
- Reduce synchronous operations.
- Optimize browser startup.
- Avoid unnecessary background services.
- Implement lazy initialization where safe.
- Measure cold and warm startup.

## Memory optimization
- Monitor per-tab memory consumption.
- Intelligent background tab suspension.
- Safe renderer lifecycle management.
- Memory pressure handling.
- Resource-aware background throttling.
- Configurable memory limits.
- Efficient cache management.

## CPU optimization
- Identify unnecessary background activity.
- Reduce unnecessary polling.
- Optimize UI rendering.
- Avoid redundant IPC.
- Profile expensive operations.
- Optimize application-side work.

## GPU optimization
- Hardware acceleration diagnostics.
- GPU utilization monitoring where supported.
- NVIDIA and AMD detection.
- Video decoding diagnostics.
- Rendering performance analysis.
- Configurable GPU settings.

## Adaptive performance system

Implement these profiles:

1. Balanced.
2. Maximum Performance.
3. Gaming.
4. Battery Saver.
5. Custom.

Profiles may adjust resource scheduling, background tab behavior, and application-level workload.

Never disable sandboxing, Site Isolation, certificate verification, or important security protections to achieve better performance.

# 4. SECURITY ENGINE

Security is a first-class architectural requirement.

Use Chromium's existing security infrastructure rather than replacing it with homemade implementations.

## Required protections

- Chromium renderer sandboxing.
- Site Isolation.
- Same-Origin Policy enforcement.
- Secure process separation.
- Browser-enforced access controls.
- Secure Mojo IPC boundaries.
- Secure navigation handling.
- HTTPS certificate validation.
- Safe download handling.
- Secure profile separation.
- Secure storage permissions.

## Additional security features

- Phishing protection.
- Malicious website warnings.
- Download reputation checks.
- Extension permission auditing.
- Suspicious redirect warnings.
- Security event logging.
- Permission management.
- Certificate transparency support where practical.
- Security diagnostics dashboard.

## Security requirements

- Never disable the Chromium sandbox.
- Never run renderers with unnecessary privileges.
- Never bypass certificate validation.
- Never weaken Site Isolation for performance.
- Never expose privileged browser APIs to untrusted web content.
- Never allow arbitrary websites to access local files.
- Never store sensitive information in plaintext when protected storage is appropriate.
- Never silently grant camera, microphone, location, or notification permissions.
- Validate every browser-to-renderer trust boundary.
- Audit all custom Mojo interfaces.
- Minimize the browser process attack surface.

Create automated security tests for navigation, permissions, origin isolation, downloads, and browser-to-renderer boundaries.

# 5. PRIVACY ENGINE

Implement a dedicated privacy system.

Features:

- Tracker blocking.
- Advertisement blocking.
- Third-party cookie restrictions.
- Fingerprinting protection.
- Cookie isolation.
- Per-site storage controls.
- Automatic browsing data cleanup.
- HTTPS upgrades.
- DNS-over-HTTPS.
- Private browsing profiles.
- Per-site permission controls.
- Configurable privacy levels.

Use maintained filter lists and implement update mechanisms.

Privacy modes:

1. Standard.
2. Strict.
3. Maximum Practical Privacy.
4. Custom.

Strict privacy must not silently break ordinary browsing without informing users.

Do not advertise complete anonymity or perfect fingerprint protection.

# 6. GAMING ENGINE

Build gaming-oriented browser functionality.

Features:

- Gaming mode.
- Optional game detection with explicit consent.
- Background tab optimization.
- Gaming workspaces.
- CPU monitoring.
- GPU monitoring.
- RAM monitoring.
- Optional performance overlay.
- Configurable browser resource limits.
- Gaming-specific startup profiles.
- Twitch and YouTube integrations.

Do not suspend tabs playing audio, video, streams, or active communications without appropriate safeguards.

Do not sacrifice security to improve gaming performance.

# 7. USER INTERFACE

Create a premium, futuristic interface.

Visual direction:

- Dark charcoal and black.
- Subtle electric-blue and purple accents.
- Minimalist design.
- Smooth animations.
- Premium typography.
- Refined spacing.
- High-quality icons.
- Customizable themes.

Features:

- Vertical tabs.
- Traditional horizontal tabs option.
- Split-screen browsing.
- Workspaces.
- Sidebar.
- Command palette.
- Custom keyboard shortcuts.
- Customizable toolbar.
- Settings dashboard.
- Performance dashboard.
- Privacy dashboard.
- Security dashboard.

The interface must feel like a professionally developed desktop application, not a website.

# 8. BROWSER FUNCTIONALITY

Implement:

- Navigation.
- Tabs.
- Windows.
- Bookmarks.
- History.
- Downloads.
- Session restoration.
- Crash recovery.
- Multiple profiles.
- Private browsing.
- Find in page.
- Zoom.
- Fullscreen.
- Developer tools integration.
- Search engine configuration.
- Extension architecture investigation and implementation.
- Import/export functionality.
- PDF viewing where supported.
- Native file dialogs.

Document any Chromium Chrome-layer features that are not included in //content and determine appropriate implementation strategies.

Do not claim full Chrome extension compatibility until it has been demonstrated and tested.

# 9. LINUX INTEGRATION

First-class Linux support.

Target:

- Nobara Linux.
- Fedora.
- KDE Plasma.
- Wayland.
- X11.

Support NVIDIA and AMD graphics where possible.

Provide:

- Native application integration.
- RPM packaging.
- Flatpak packaging strategy.
- Desktop entries.
- Application icons.
- File associations.
- Notifications.
- Native file dialogs.

Test on actual Linux environments.

# 10. ENGINEERING AND MAINTENANCE

Create a maintainable architecture.

Requirements:

- Modular source code.
- Clear component boundaries.
- Documented APIs.
- Unit tests.
- Integration tests.
- Performance benchmarks.
- Security tests.
- Automated build checks.
- Structured logging.
- Crash diagnostics.
- Dependency auditing.

Create:

- ROADMAP.md
- ARCHITECTURE.md
- BUILDING.md
- SECURITY.md
- PERFORMANCE.md
- CHANGELOG.md
- CONTRIBUTING.md

## Chromium maintenance

This is particularly important.

Implement a documented Chromium update strategy.

- Track upstream stable releases.
- Track security advisories.
- Identify custom patches.
- Minimize divergence from upstream.
- Test every Chromium update.
- Maintain reproducible build configuration.
- Document dependency versions.
- Never leave the browser indefinitely on an outdated Chromium revision.

# 11. DEVELOPMENT PHASES

Work sequentially.

Do not attempt to implement the entire browser simultaneously.

## Phase 0 — Architecture and feasibility

Inspect the environment.

Determine:
- Compiler versions.
- Rust toolchain.
- GN and Ninja availability.
- Qt availability.
- Chromium build dependencies.
- Disk space.
- RAM.
- GPU.
- Linux display environment.

Evaluate Chromium Content API embedding requirements.

Determine the actual build complexity.

Produce the architecture and roadmap.

Do not begin a massive Chromium build without first checking available storage and build resources.

## Phase 1 — Chromium foundation

- Obtain and configure Chromium source.
- Configure GN.
- Build the required Chromium targets.
- Create the Content API embedder.
- Implement browser process initialization.
- Implement ContentBrowserClient.
- Implement browser window.
- Implement WebContents.
- Implement navigation.
- Render real websites.

Deliver a functioning browser before proceeding.

## Phase 2 — Browser functionality

- Tabs.
- Bookmarks.
- History.
- Downloads.
- Profiles.
- Settings.
- Workspaces.
- Split screen.
- Session recovery.

## Phase 3 — Performance

- Resource monitoring.
- Background tab management.
- Adaptive performance profiles.
- GPU diagnostics.
- Startup optimization.
- Benchmarking.

## Phase 4 — Privacy

- Tracker blocking.
- Cookie management.
- DNS-over-HTTPS.
- Fingerprinting defenses.
- Private profiles.
- Permission management.

## Phase 5 — Security

- Security center.
- Download protection.
- Phishing protection.
- Extension auditing.
- Security tests.
- Threat model documentation.

## Phase 6 — Gaming

- Gaming mode.
- Game detection.
- Resource management.
- Gaming workspaces.
- Performance overlay.

## Phase 7 — Polish

- UI refinement.
- Accessibility.
- Performance tuning.
- Error handling.
- Stability testing.

## Phase 8 — Release preparation

- Security audit.
- Chromium update workflow.
- Linux packaging.
- Documentation.
- Automated testing.
- Release builds.

# 12. CLAUDE CODE EXECUTION RULES

You must operate like a professional software engineering team.

1. Inspect before changing anything.
2. Do not assume dependencies are installed.
3. Do not fabricate functionality.
4. Do not create fake browser components.
5. Do not leave placeholder implementations presented as complete features.
6. Compile frequently.
7. Run tests frequently.
8. Fix errors before proceeding.
9. Maintain documentation.
10. Keep a persistent record of completed and remaining work.
11. Make sensible engineering decisions independently.
12. Ask for user input only when genuinely necessary.
13. Do not replace Chromium Content API with a higher-level webview.
14. Never weaken security to improve benchmark scores.
15. Prioritize working software over visual demonstrations.

If a feature cannot be implemented with the current architecture, explain why and investigate a technically valid alternative.

Do not silently skip requirements.

# 13. FIRST EXECUTION TASK

Start by examining the existing repository and development environment.

Then:

1. Evaluate Chromium Content API integration.
2. Explain the exact architecture you intend to use.
3. Identify technical risks and limitations.
4. Estimate build storage and resource requirements.
5. Create the project documentation.
6. Establish the Chromium source/build workflow.
7. Implement the first functional browser milestone.
8. Compile and test it.
9. Update ROADMAP.md with actual progress.

Do not stop after writing a plan.

Begin implementation immediately after the architecture is established.

# FINAL OBJECTIVE

Build VELOCITY into a real, maintainable, high-performance, privacy-focused and security-conscious Chromium browser.

We want exceptional performance, strong security, practical privacy, excellent Linux integration, and a premium user experience.

Every performance claim must be benchmarked.

Every security claim must be backed by implementation and testing.

Every feature must work.

**VELOCITY — Fast. Private. In Control.**
