#ifndef MAGE_RUNTIME_H__
#define MAGE_RUNTIME_H__

#include "mage/config.h"
#include "mage/runtime/core.h"

#if defined(MAGE_BUILD_XTENSA) || defined(MAGE_BUILD_XPLORER)
#  include "mage/runtime/xtensa.h"
#endif

#if defined(MAGE_BUILD_HOST) || defined(MAGE_BUILD_HEXAGON)
#  include "mage/runtime/context.h"
#  include "mage/runtime/logger.h"
#  include "mage/runtime/thread_object.h"
#  include "mage/runtime/thread_buffer.h"
#  include "mage/runtime/systrace.h"
#  include "mage/runtime/memory.h"
#  include "mage/runtime/array.h"
#  include "mage/runtime/mat.h"
#  include "mage/runtime/cl_mem.h"
#  include "mage/runtime/xtensa_mat.h"
#  include "mage/runtime/worker_pool.h"
#  if defined(MAGE_ENABLE_NN)
#    include "mage/runtime/nn.h"
#  endif // MAGE_ENABLE_NN
#  if defined(MAGE_ENABLE_OPENCL)
#    include "mage/runtime/opencl.h"
#  endif // MAGE_ENABLE_OPENCL
#  if (defined(MAGE_ENABLE_HEXAGON) || defined(MAGE_BUILD_HEXAGON))
#    include "mage/runtime/hexagon.h"
#  endif
#  if defined(MAGE_ENABLE_XTENSA)
#    include "mage/runtime/xtensa.h"
#  endif
#endif

#endif // MAGE_RUNTIME_H__