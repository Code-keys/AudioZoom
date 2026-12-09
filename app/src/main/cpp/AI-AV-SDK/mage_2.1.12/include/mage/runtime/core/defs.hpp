#ifndef MAGE_RUNTIME_CORE_DEFS_HPP__
#define MAGE_RUNTIME_CORE_DEFS_HPP__

#include "mage/config.h"

#define MAGE_TAG    "mage2.0"

// c++ version check
#if defined(MAGE_CXX_STANDARD_11)
#  if (__cplusplus < 201103L) && (defined(_MSC_VER) && _MSC_VER < 1900)
#    error "C++ versions less than C++11 are not supported."
#  endif // (__cplusplus < 201103L) && (defined(_MSC_VER) && _MSC_VER < 1900)
#else
#  error "undefined c++ standard."
#endif // MAGE_CXX_STANDARD_11

// visibility
#if (defined(MAGE_BUILD_WIN) || defined(__CYGWIN__))
#  if defined(MAGE_API_EXPORTS)
#    if defined(__GNUC__)
#      define MAGE_EXPORTS __attribute__((dllexport))
#    else
#      define MAGE_EXPORTS __declspec(dllexport)
#    endif // MAGE_API_EXPORTS
#  else
#    define MAGE_EXPORTS
#  endif // MAGE_API_EXPORTS
#else
#  if (__GNUC__ >= 4) && defined(MAGE_API_EXPORTS)
#    define MAGE_EXPORTS __attribute__((visibility("default")))
#  else
#    define MAGE_EXPORTS
#  endif // (__GNUC__ >= 4) && defined(MAGE_API_EXPORTS)
#endif // (defined(MAGE_BUILD_WIN) || defined(__CYGWIN__))

// inline
#if !defined(MAGE_INLINE)
#  if defined(__cplusplus)
#    define MAGE_INLINE static inline
#  elif defined(_MSC_VER)
#    define MAGE_INLINE __inline
#  else
#    define MAGE_INLINE static
#  endif // __cplusplus
#endif // MAGE_INLINE

// no static inline
#if !defined(MAGE_NO_STATIC_INLINE)
#  if defined(__cplusplus)
#    define MAGE_NO_STATIC_INLINE inline
#  elif defined(_MSC_VER)
#    define MAGE_NO_STATIC_INLINE __inline
#  else
#    define MAGE_NO_STATIC_INLINE
#  endif // __cplusplus
#endif // MAGE_NO_STATIC_INLINE

// always inline
#if !defined(MAGE_ALWAYS_INLINE)
#  if defined(__GNUC__) && (__GNUC__ > 3 || (__GNUC__ == 3 && __GNUC_MINOR__ >= 1))
#    define MAGE_ALWAYS_INLINE inline __attribute__((always_inline))
#  elif defined(_MSC_VER)
#    define MAGE_ALWAYS_INLINE __forceinline
#  else
#    define MAGE_ALWAYS_INLINE inline
#  endif // _MSC_VER
#endif // MAGE_ALWAYS_INLINE

// always inline
#if !defined(MAGE_NO_INLINE)
#  define MAGE_NO_INLINE __attribute__((noinline))
#endif // MAGE_NO_INLINE

// noreturn, unused and unused result
#if defined(__clang__)
#  if __has_feature(cxx_attributes)
#    define MAGE_NORETURN [[noreturn]]
#  else
#    define MAGE_NORETURN __attribute__((noreturn))
#  endif // __has_feature(cxx_attributes)
#  define MAGE_UNUSED_RESULT __attribute__((warn_unused_result))
#elif defined(__GNUC__)
#  define MAGE_NORETURN __attribute__((noreturn))
#  define MAGE_UNUSED_RESULT __attribute__((warn_unused_result))
#else
#  define MAGE_NORETURN
#  define MAGE_UNUSED_RESULT
#endif // __clang__

#if !defined(MAGE_DISABLE_COPY_AND_ASSIGN)
#  define MAGE_DISABLE_COPY_AND_ASSIGN(CLASSNAME)            \
          CLASSNAME(const CLASSNAME &) = delete;             \
          CLASSNAME &operator=(const CLASSNAME &) = delete;  \
          CLASSNAME(CLASSNAME &&) = delete;                  \
          CLASSNAME &operator=(CLASSNAME &&) = delete;
#endif // MAGE_DISABLE_COPY_AND_ASSIGN

#if (defined(__ARM_NEON) || defined(__ARM_NEON__))
#  define MAGE_ENABLE_NEON
#  if defined(MAGE_ARM82) && defined(__aarch64__)
#    define MAGE_ENABLE_NEON_FP16
#  endif // MAGE_ENABLE_NEON
#endif // (defined(__ARM_NEON) || defined(__ARM_NEON__))

/**
 * @defgroup runtime Runtime
 * @{
 *      @defgroup core Runtime Core
 *      @{
 *           @defgroup defs Runtime Core Defs
 *      @}
 * @}
*/

/**
 * @addtogroup defs
 * @{
*/

namespace mage_internal
{
    /**
     * @brief Utility function to ignore unused variables and suppress compiler warnings.
     *
     * @tparam T Type of the variable.
     *
     * @param[in] var Variable to be ignored.
     *
     * @ingroup core
     */
    template<typename T> void ignore_unused_variable(const T&) {}
}

/**
 * @brief Macro to mark a variable as unused.
 *
 * This macro uses the `ignore_unused_variable` utility function to suppress compiler warnings about unused variables.
 *
 * @param[in] var Variable to be marked as unused.
 */
#define MAGE_UNUSED(var) mage_internal::ignore_unused_variable(var)

/**
 * @brief Macro to align a value to a specified boundary.
 *
 * This macro performs alignment by rounding up to the nearest multiple of the specified alignment.
 *
 * @param[in] x Value to be aligned.
 * @param[in] a Alignment boundary.
 *
 * @return Aligned value.
 */
#define MAGE_ALIGN(x, a)    (((x) + (a) - 1) / (a) * (a))

/**
 * @brief Macro to define a type alias for a function pointer.
 *
 * This macro defines a type alias for an OpenCL function pointer to simplify the declaration
 * and usage of function pointers.
 *
 * @param func The name of the function pointer.
 */
#if !defined(MAGE_API_DEF)
#  define MAGE_API_DEF(func)    using func##API
#endif // MAGE_API_DEF

/**
 * @brief Macro to declare and initialize a function pointer variable.
 *
 * This macro is used to declare and initialize a function pointer variable.
 * It helps in the dynamic loading of OpenCL functions.
 *
 * @param func The name of the function pointer variable.
 */
#if !defined(MAGE_API_PTR)
#  define MAGE_API_PTR(func)    func##API func = MI_NULL
#endif // MAGE_API_PTR

/**
 * @brief Macro to load a symbol from a dynamic library handle
 *
 * This macro is designed to be used within a `do-while(0)` loop in a constructor to
 * load a function symbol from a given dynamic library handle. If the symbol is found,
 * it is assigned to the provided function pointer variable. If not found, an error
 * message is printed.
 *
 * @param handle  The dynamic library handle from which to load the symbol
 * @param func    The name of the function symbol to load and the variable to assign it to
 */
#if !defined(MAGE_DLSYM_API)
#  define MAGE_DLSYM_API(handle, func)                                                  \
    {                                                                                   \
        MI_VOID *ptr = dlsym(handle, #func);                                            \
        if (ptr)                                                                        \
        {                                                                               \
            func = reinterpret_cast<func##API>(ptr);                                    \
        }                                                                               \
        else                                                                            \
        {                                                                               \
            std::string info = std::string("dlsym ") + #func + std::string(" failed");  \
            info += std::string("(") + std::string(dlerror()) + std::string(")");       \
            MAGE_PRINTE(MAGE_TAG, "%s\n", info.c_str());                                \
            break;                                                                      \
        }                                                                               \
    }
#endif // MAGE_DLSYM_API

/**
 * @brief Macro to load a symbol from a adreno gpu platform dynamic library handle
 *
 * This macro is designed to be used within a `do-while(0)` loop in a constructor to
 * load a function symbol from a given dynamic library handle. If the symbol is found,
 * it is assigned to the provided function pointer variable. If not found, an error
 * message is printed.
 *
 * @param handle  The dynamic library handle from which to load the symbol
 * @param func    The name of the function symbol to load and the variable to assign it to
 */
#if !defined(MAGE_DLSYM_API_ADRENO)
#  define MAGE_DLSYM_API_ADRENO(handle, func)                                           \
    {                                                                                   \
        MI_VOID *ptr = dlsym(handle, #func);                                            \
        if (ptr)                                                                        \
        {                                                                               \
            func = reinterpret_cast<func##API>(ptr);                                    \
        }                                                                               \
        else                                                                            \
        {                                                                               \
            std::string info = std::string("dlsym ") + #func + std::string(" failed");  \
            info += std::string("(") + std::string(dlerror()) + std::string(")");       \
            info += std::string(", Note: ignore this error message if not adreno gpu"); \
            MAGE_PRINTE(MAGE_TAG, "%s\n", info.c_str());                                \
            break;                                                                      \
        }                                                                               \
    }
#endif // MAGE_DLSYM_API_ADRENO

/**
 * @brief Macro to load a symbol from a mali gpu platform dynamic library handle
 *
 * This macro is designed to be used within a `do-while(0)` loop in a constructor to
 * load a function symbol from a given dynamic library handle. If the symbol is found,
 * it is assigned to the provided function pointer variable. If not found, an error
 * message is printed.
 *
 * @param handle  The dynamic library handle from which to load the symbol
 * @param func    The name of the function symbol to load and the variable to assign it to
 */
#if !defined(MAGE_DLSYM_API_MALI)
#  define MAGE_DLSYM_API_MALI(handle, func)                                             \
    {                                                                                   \
        MI_VOID *ptr = dlsym(handle, #func);                                            \
        if (ptr)                                                                        \
        {                                                                               \
            func = reinterpret_cast<func##API>(ptr);                                    \
        }                                                                               \
        else                                                                            \
        {                                                                               \
            std::string info = std::string("dlsym ") + #func + std::string(" failed");  \
            info += std::string("(") + std::string(dlerror()) + std::string(")");       \
            info += std::string(", Note: ignore this error message if not mali gpu");   \
            MAGE_PRINTE(MAGE_TAG, "%s\n", info.c_str());                                \
            break;                                                                      \
        }                                                                               \
    }
#endif // MAGE_DLSYM_API_MALI

/**
 * @}
*/

#endif // MAGE_RUNTIME_CORE_DEFS_HPP__