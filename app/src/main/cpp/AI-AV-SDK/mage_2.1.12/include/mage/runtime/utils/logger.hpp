#ifndef MAGE_RUNTIME_UTILS_LOGGER_HPP__
#define MAGE_RUNTIME_UTILS_LOGGER_HPP__

#include "mage/runtime/core.h"

#include <string>
#include <memory>
#include <map>

/**
 * @defgroup runtime Runtime
 * @{
 *      @defgroup utils Utils
 *      @{
 *          @defgroup logger Logger
 *      @}
 * @}
*/

/**
 * @addtogroup logger
 * @{
*/

/**
 * @brief Log a message without context, tag, log level, and format.
 *
 * @param tag    The tag associated with the log message.
 * @param level  The log level (e.g. ERROR, INFO, DEBUG).
 * @param format The format string for the log message.
 * @param ...    Additional arguments for formatting the log message.
 *
 * @note  If on Android, the log print can only support 1023 characters maximum per line.
 *        For long message, consider using '\n' to split into multiple lines or use multiple log prints.
 *
 * @code
 * MAGE_PRINT(TAG, LogLevel::DEBUG, "%s \n %s \n %s \n", str1, str2, str3);
 * @endcode
 */
#define MAGE_PRINT(tag, level, format, ...)                                                            \
    do {                                                                                               \
            mage::Print(tag, level, format, ##__VA_ARGS__);                                            \
    } while (0)

/**
 * @brief Log an error message with file, function, and line information without context.
 */
#define MAGE_PRINTE(tag, format, ...)                                                                  \
        MAGE_PRINT(tag, mage::LogLevel::ERROR, "%s[%s:%d] " format,                                    \
                   __FUNCTION__, __FILE__, __LINE__, ##__VA_ARGS__)

/**
 * @brief Log an informational message without context.
 */
#define MAGE_PRINTI(tag, format, ...)                                                                  \
        MAGE_PRINT(tag, mage::LogLevel::INFO, format, ##__VA_ARGS__)

/**
 * @brief Log a debug message without context.
 */
#define MAGE_PRINTD(tag, format, ...)                                                                  \
        MAGE_PRINT(tag, mage::LogLevel::DEBUG, format, ##__VA_ARGS__)

/**
 * @brief Logs a message with a specified context, tag, log level, and format.
 *
 * @param ctx    The pointer to the Context object.
 * @param tag    The tag associated with the log message.
 * @param level  The log level (e.g. ERROR, INFO, DEBUG).
 * @param format The format string for the log message.
 * @param ...    Additional arguments for formatting the log message.
 *
 * @note  If on Android, the log print can only support 1023 characters maximum per line.
 *        For long message, consider using '\n' to split into multiple lines or use multiple log prints.
 *
 * @code
 * MAGE_LOG(ctx, TAG, LogLevel::DEBUG, "%s \n %s \n %s \n", str1, str2, str3);
 * @endcode
 */
#define MAGE_LOG(ctx, tag, level, format, ...)                                                         \
    do {                                                                                               \
        if ((ctx) && (ctx)->GetLogger())                                                               \
            (ctx)->GetLogger()->Log(tag, level, format, ##__VA_ARGS__);                                \
        else                                                                                           \
            MAGE_PRINT(tag, level, format, ##__VA_ARGS__);                                             \
    } while (0)


/**
 * @brief Logs an error message with file, function, and line information.
 */
#define MAGE_LOGE(ctx, tag, format, ...)                                                               \
        MAGE_LOG(ctx, tag, mage::LogLevel::ERROR, "%s[%s:%d] " format,                                 \
                 __FUNCTION__, __FILE__, __LINE__, ##__VA_ARGS__)

/**
 * @brief Logs an informational message.
 */
#define MAGE_LOGI(ctx, tag, format, ...)                                                               \
        MAGE_LOG(ctx, tag, mage::LogLevel::INFO, format, ##__VA_ARGS__)

/**
 * @brief Logs a debug message.
 */
#define MAGE_LOGD(ctx, tag, format, ...)                                                               \
        MAGE_LOG(ctx, tag, mage::LogLevel::DEBUG, format, ##__VA_ARGS__)

/**
 * @brief Adds an error string to the logger, including file, function, and line information.
 *
 * @param ctx  The pointer to the Context object.
 * @param info The error information to be added.
 */
#define MAGE_ADD_ERROR_STRING(ctx, info)                                                               \
    do {                                                                                               \
        if ((ctx) && (ctx)->GetLogger())                                                               \
            (ctx)->GetLogger()->AddErrorString(__FILE__, __FUNCTION__, __LINE__, info);                \
    } while (0)

/**
 * @brief Returns with error handling, adding an error string to the logger if the status is ERROR.
 *
 * @param ctx The pointer to the Context object.
 * @param ret The status to be checked.
 */
#define MAGE_RETURN(ctx, ret)                                                                          \
    do {                                                                                               \
        if (mage::Status::ERROR == ret)                                                                \
        {                                                                                              \
            MAGE_ADD_ERROR_STRING(ctx, "fail");                                                        \
        }                                                                                              \
        return ret;                                                                                    \
    } while (0)

/**
 * @}
*/

namespace mage
{
/**
 * @addtogroup utils
 * @{
*/

/**
 * @brief Print a formatted message with the specified tag, log level, and format.
 *        Message will be printed using logcat on Android, Farf on Hexagon, and stdout on other platforms.
 *
 * @param tag    The tag associated with the log message.
 * @param level  The log level for the message.
 * @param format The format string for the log message.
 * @param ...    Additional arguments for formatting the log message.
 *
 * @note  If on Android, the log print can only support 1023 characters maximum per line.
 *        For long message, consider using '\n' to split into multiple lines or use multiple log prints.
 *
 * @code
 * Print(TAG, LogLevel::DEBUG, "%s \n %s \n %s \n", str1, str2, str3);
 * @endcode
 */
MAGE_EXPORTS MI_VOID Print(const MI_CHAR *tag, LogLevel level, const MI_CHAR *format, ...);

/**
 * @brief Print a formatted message with the specified tag, log level, and format to stdout.
 *
 * @param tag    The tag associated with the log message.
 * @param level  The log level for the message.
 * @param format The format string for the log message.
 * @param ...    Additional arguments for formatting the log message.
 */
MAGE_EXPORTS MI_VOID StdoutPrint(const MI_CHAR *tag, LogLevel level, const MI_CHAR *format, ...);

/**
 * @brief Print a formatted message with the specified tag, log level, and format to a file.
 *
 * @param fp     The file pointer.
 * @param tag    The tag associated with the log message.
 * @param level  The log level for the message.
 * @param format The format string for the log message.
 * @param ...    Additional arguments for formatting the log message.
 */
MAGE_EXPORTS MI_VOID FilePrint(FILE *fp, const MI_CHAR *tag, const MI_CHAR *format, ...);

/**
 * @brief Print a formatted message with the specified tag, log level, and format to logcat.
 *        This function is only available on Android.
 *
 * @param tag    The tag associated with the log message.
 * @param level  The log level for the message.
 * @param format The format string for the log message.
 * @param ...    Additional arguments for formatting the log message.
 *
 * @note  Android log print can only support 1023 characters maximum per line.
 *        For long message, consider using '\n' to split into multiple lines or use multiple log prints.
 *
 * @code
 * LogcatPrint(TAG, LogLevel::DEBUG, "%s \n %s \n %s \n", str1, str2, str3);
 * @endcode
 */
MAGE_EXPORTS MI_VOID LogcatPrint(const MI_CHAR *tag, LogLevel level, const MI_CHAR *format, ...);

/**
 * @brief Print a formatted message with the specified log level and format to Farf.
 *        This function is only available on Hexagon.
 *
 * @param level  The log level for the message.
 * @param format The format string for the log message.
 * @param ...    Additional arguments for formatting the log message.
 */
MAGE_EXPORTS MI_VOID FarfPrint(LogLevel level, const MI_CHAR *format, ...);

/**
 * @brief Logger class for handling logging and error string management.
 *
 * This class provides functionality for logging messages, adding error strings, and retrieving error information.
 */
class MAGE_EXPORTS Logger
{
public:
    /**
     * @brief Constructor for the Logger class.
     *
     * @param output_map Log output and Log level map, to support multi log output.
     * @param file The file associated with the logger.
     */
    Logger(const std::map<LogOutput, LogLevel> &output_map, const std::string &file);

    /**
     * @brief Destructor for the Logger class.
     */
    ~Logger();

    /**
     * @brief Logs a formatted message with the specified tag, log level, and format.
     *
     * @param tag The tag associated with the log message.
     * @param level The log level for the message.
     * @param format The format string for the log message.
     * @param ... Additional arguments for formatting the log message.
     */
    MI_VOID Log(const MI_CHAR *tag, LogLevel level, const MI_CHAR *format, ...);

    /**
     * @brief Adds an error string to the logger.
     *
     * @param file The file associated with the error.
     * @param func The function name associated with the error.
     * @param line The line number associated with the error.
     * @param info Additional information about the error.
     */
    MI_VOID AddErrorString(const MI_CHAR *file, const MI_CHAR *func, MI_S32 line, const MI_CHAR *info);

    /**
     * @brief Get the accumulated error string.
     *
     * @return The accumulated error string.
     */
    std::string GetErrorString();

    /**
     * @brief Disable copy and assignment constructor.
     */
    MAGE_DISABLE_COPY_AND_ASSIGN(Logger);

private:
    class Impl;                     /*!< Forward declaration of the logger implementation class. */
    std::shared_ptr<Impl> m_impl;   /*!< Pointer to the logger implementation class. */
};

/**
 * @}
*/
} // namespace mage

#endif // MAGE_RUNTIME_UTILS_LOGGER_HPP__