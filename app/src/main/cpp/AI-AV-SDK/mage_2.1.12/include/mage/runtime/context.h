#ifndef MAGE_RUNTIME_CONTEXT_H__
#define MAGE_RUNTIME_CONTEXT_H__

#include "mage/config.h"

#if defined(MAGE_BUILD_HOST)
#  include "mage/runtime/context/host/context.hpp"
#elif defined(MAGE_BUILD_HEXAGON)
#  include "mage/runtime/context/hexagon/context.hpp"
#endif // MAGE_BUILD_HOST

#endif // MAGE_RUNTIME_CONTEXT_H__