#ifndef MAGE_RUNTIME_CORE_TYPES_SCOPE_GUARD_HPP__
#define MAGE_RUNTIME_CORE_TYPES_SCOPE_GUARD_HPP__

#include "mage/runtime/core/types/built-in.hpp"

#include <functional>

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
 * @brief Class for scope-based resource cleanup.
 *
 * This class ensures that a specified cleanup function is called
 * when the object goes out of scope, providing RAII-style resource management.
 */
class MAGE_EXPORTS ScopeGuard
{
public:
    /**
     * @brief Constructor for ScopeGuard class.
     *
     * @param on_exit The function to be called when the object is destroyed.
     */
    ScopeGuard(std::function<MI_VOID()> on_exit) : m_on_exit(std::move(on_exit))
    {}

    /**
     * @brief Destructor for ScopeGuard.
     *
     * Invokes the cleanup function provided at construction.
     */
    ~ScopeGuard()
    {
        m_on_exit();
    }

private:
    std::function<MI_VOID()> m_on_exit; /*!< The cleanup function to be called on scope exit. */
};

/**
 * @}
 */

} // namespace mage

#endif // MAGE_RUNTIME_CORE_TYPES_SCOPE_GUARD_HPP__
