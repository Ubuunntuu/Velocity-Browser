#ifndef VELOCITY_RENDERER_COSMETIC_FILTER_AGENT_H_
#define VELOCITY_RENDERER_COSMETIC_FILTER_AGENT_H_

namespace content {
class RenderFrame;
}

// Element hiding in page processes (velocity/common/cosmetic_filter.h).
// Per frame: when a document starts, the site's own hiding rules are added
// as a user stylesheet (the page can't see, override or remove it); then
// the DOM's class and id names are scanned a few times while the page
// loads, adding only the generic rules for names the page really uses.
namespace velocity {

void AttachCosmeticFilterAgent(content::RenderFrame* frame);

}  // namespace velocity

#endif  // VELOCITY_RENDERER_COSMETIC_FILTER_AGENT_H_
