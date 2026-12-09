#ifndef MAGE_RUNTIME_WORKER_POOL_H__
#define MAGE_RUNTIME_WORKER_POOL_H__

#include "mage/config.h"

#if defined(MAGE_BUILD_HEXAGON)
#  include "mage/runtime/worker_pool/hexagon/worker_pool.hpp"
#elif defined(MAGE_BUILD_HOST) // MAGE_BUILD_HOST
#  include "mage/runtime/worker_pool/host/worker_pool.hpp"
#endif // MAGE_BUILD_HEXAGON

#endif // MAGE_RUNTIME_WORKER_POOL_H__