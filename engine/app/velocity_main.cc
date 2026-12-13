#include "content/public/app/content_main.h"
#include "velocity/app/velocity_main_delegate.h"

int main(int argc, const char** argv) {
  velocity::VelocityMainDelegate delegate;
  content::ContentMainParams params(&delegate);
  params.argc = argc;
  params.argv = argv;
  return content::ContentMain(std::move(params));
}
