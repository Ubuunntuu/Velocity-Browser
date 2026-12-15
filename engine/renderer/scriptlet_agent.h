#ifndef VELOCITY_RENDERER_SCRIPTLET_AGENT_H_
#define VELOCITY_RENDERER_SCRIPTLET_AGENT_H_

namespace content {
class RenderFrame;
}

// Runs the scriptlets (velocity/common/scriptlets.h) that apply to a
// frame's site in its page world, before any page script, while ad
// blocking is on for the page.
namespace velocity {

void AttachScriptletAgent(content::RenderFrame* frame);

}  // namespace velocity

#endif  // VELOCITY_RENDERER_SCRIPTLET_AGENT_H_
