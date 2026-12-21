#ifndef VELOCITY_EXTENSIONS_BROWSER_API_VELOCITY_EXTENSION_FUNCTION_H_
#define VELOCITY_EXTENSIONS_BROWSER_API_VELOCITY_EXTENSION_FUNCTION_H_

#include "extensions/browser/extension_function.h"

// Declares a one-method ExtensionFunction (Run() defined in the .cc).
#define VELOCITY_FUNCTION(Class, name, histogram) \
  class Class : public ExtensionFunction {        \
   public:                                        \
    DECLARE_EXTENSION_FUNCTION(name, histogram)   \
                                                  \
   private:                                       \
    ~Class() override = default;                  \
    ResponseAction Run() override;                \
  }

#endif  // VELOCITY_EXTENSIONS_BROWSER_API_VELOCITY_EXTENSION_FUNCTION_H_
