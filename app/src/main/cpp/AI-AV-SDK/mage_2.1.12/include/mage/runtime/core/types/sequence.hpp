#ifndef MAGE_RUNTIME_CORE_TYPES_SEQUENCE_HPP__
#define MAGE_RUNTIME_CORE_TYPES_SEQUENCE_HPP__

#include "mage/runtime/core/types/built-in.hpp"

/**
 * @defgroup runtime Runtime
 * @{
 *      @defgroup core Runtime Core
 *      @{
 *           @defgroup types Runtime Core Types
 *      @}
 * @}
 */

namespace mage
{

/**
 * @addtogroup types
 * @{
 */

/**
 * @brief Structure representing a sequence of elements.
 *
 * This structure holds a pointer to data and its length.
 */
template <typename Tp>
struct Sequence
{
    Tp    *data; /*!< Pointer to the data. */
    MI_S32 len;  /*!< Length of the data. */
};

/**
 * @}
 */

} // namespace mage

#endif // MAGE_RUNTIME_CORE_TYPES_SEQUENCE_HPP__