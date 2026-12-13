# Changelog

## Unreleased
- Phase 0 architecture and docs.
- First working build of the Content API embedder on Chromium 159.0.8154.58.
- Fixed for current Chromium API: const GetPath, scoped_refptr resource bytes,
  WidgetDelegate (WidgetDelegateView is restricted), LanguageTag locale.
- Own ViewsDelegate/LayoutProvider and velocity.pak (no test-only deps).
- Security guard now scoped to the browser process (child processes legitimately
  receive internal switches such as --no-zygote-sandbox).
- Build/fetch monitor app (Qt).
- Window layout switched to BoxLayout: the toolbar no longer swallows the
  window; pages render (Wikipedia verified).
- build.sh: default targets passed as separate arguments.
- Tabs: tab strip, new/close/switch, keyboard shortcuts reserved from pages,
  links opening in new tabs next to the opener, popup blocker for
  gesture-less window.open().
- History: visits recorded via Chromium's HistoryService (http/https only,
  credentials stripped); chrome://history page with search, delete, clear all
  and paging under a strict CSP; Ctrl+H; chrome:// URLs typable in the omnibox.
