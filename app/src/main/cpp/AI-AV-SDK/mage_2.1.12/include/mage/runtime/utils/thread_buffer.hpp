#ifndef MAGE_RUNTIME_UTILS_HOST_THREAD_BUFFER_HPP__
#define MAGE_RUNTIME_UTILS_HOST_THREAD_BUFFER_HPP__

#include "mage/runtime/context.h"
#include "mage/runtime/memory.h"
#include "mage/runtime/logger.h"

#include <thread>
#if !defined(MAGE_BUILD_XPLORER)
#  include <mutex>
#endif // MAGE_BUILD_XPLORER

/**
 * @defgroup runtime Runtime
 * @{
 *      @defgroup utils Utils
 *      @{
 *          @defgroup thread_buffer Thread Buffer
 *      @}
 * @}
*/

#if defined(MAGE_BUILD_HEXAGON)
#  define THREAD_ID                 qurt_thread_t
#  define THIS_THREAD_ID            qurt_thread_get_id()
#else
#  define  THREAD_ID                std::thread::id
#  define  THIS_THREAD_ID           std::this_thread::get_id()
#endif // MAGE_BUILD_HEXAGON

namespace mage
{
/**
 * @addtogroup thread_buffer
 * @{
*/

/**
 * @brief Class for managing thread buffers.
 *
 * This class allows the reservation, retrieval, and release of thread buffers.
 */
class MAGE_EXPORTS ThreadBuffer
{
public:
    /**
    * @brief Constructs a ThreadBuffer with a specified buffer size and memory type.
    *
    * @param ctx Pointer to the Context object.
    * @param size Size of the buffer in bytes.
    * @param mem_type Type of memory to be allocated (default is MAGE_MEM_DEFAULT).
    */
    ThreadBuffer(Context *ctx, MI_S32 size, MI_S32 mem_type = MAGE_MEM_HEAP)
                 : m_ctx(ctx), m_buffer_size(size), m_mem_type(mem_type), m_last_node(&m_first_node)
    {}

    /**
    * @brief Constructs a ThreadBuffer for specific threads with a specified buffer size and memory type.
    *
    * @param ctx Pointer to the Context object.
    * @param thread_ids Vector of thread IDs for which the buffer is allocated.
    * @param size Size of the buffer in bytes.
    * @param mem_type Type of memory to be allocated (default is MAGE_MEM_DEFAULT).
    */
    ThreadBuffer(Context *ctx, const std::vector<THREAD_ID> &thread_ids, MI_S32 size, MI_S32 mem_type = MAGE_MEM_HEAP)
                 : m_ctx(ctx), m_buffer_size(size), m_mem_type(mem_type), m_last_node(&m_first_node)
    {
        for (auto &id : thread_ids)
        {
            Buffer buffer = GetThreadBuffer(id);

            if (!buffer.IsValid())
            {
                MAGE_ADD_ERROR_STRING(m_ctx, "created thread buffer invalid ");
            }
        }
    }

    ~ThreadBuffer()
    {
        Clear();
    }

    MAGE_DISABLE_COPY_AND_ASSIGN(ThreadBuffer);

    MI_VOID Clear()
    {
        Node *current_node = m_first_node.next;
        while (current_node != MI_NULL)
        {
            Node *next = current_node->next;

            MAGE_FREE_BUFFER(m_ctx, current_node->buffer);

            current_node = next;
        }
    }

    /**
    * @brief Retrieves the buffer associated with the specified thread ID.
    *
    * This function looks up the buffer associated with a given thread ID from
    * an internal map. If the buffer for the specified thread ID does not exist,
    * it will attempt to allocate a new buffer, initialize it, and store it in the
    * map. The function also handles memory allocation failures and invalid buffer
    * scenarios, returning an empty `Buffer` object in such cases.
    *
    * @param id The thread ID for which to retrieve the buffer. If not provided,
    *           the current thread's ID is used as the default.
    *
    * @return A `Buffer` object associated with the provided thread ID. If the
    *         buffer allocation or initialization fails, an empty `Buffer` is returned.
    */
    Buffer GetThreadBuffer(const THREAD_ID id = THIS_THREAD_ID)
    {
        // 1. check if the buffer is already in the list
        Node *current_node = m_first_node.next;
        while (current_node != MI_NULL)
        {
            if (id == current_node->thread_id)
            {
                return current_node->buffer;
            }

            current_node = current_node->next;
        }

        // 2. insert the buffer into the list
        {
#if !defined(MAGE_BUILD_XPLORER)
            std::unique_lock<std::mutex> lock(m_mutex);
#endif // MAGE_BUILD_XPLORER

            MI_S32 node_offset = MAGE_ALIGN(m_buffer_size, alignof(Node));
            Buffer buffer = MAGE_ALLOC_BUFFER(m_ctx, m_mem_type, (node_offset + sizeof(Node)), 0);
            if (!buffer.IsValid())
            {
                MAGE_ADD_ERROR_STRING(m_ctx, "MAGE_ALLOC_BUFFER failed.");
                return Buffer();
            }

            buffer.Resize(m_buffer_size);
            Node *new_node = (Node*)(static_cast<MI_U8*>(buffer.m_origin) + node_offset);

            new_node->thread_id = id;
            new_node->buffer    = buffer;
            new_node->next      = MI_NULL;
            m_last_node->next   = new_node;
            m_last_node         = new_node;

            return buffer;
        }

        return Buffer();
    }

    /**
    * @brief Retrieves the thread-specific data of type `Tp`.
    *
    * This template function retrieves the buffer associated with a specific thread ID
    * and interprets the buffer's data as a pointer to the specified type `Tp`. If the
    * buffer is invalid, an error message is added to the context and a `nullptr` is returned.
    *
    * @tparam Tp The type to which the buffer data should be cast.
    *
    * @param id The thread ID for which to retrieve the data. If not provided, the current thread's ID
    *           is used as the default.
    *
    * @return A pointer to the data of type `Tp` associated with the thread, or `nullptr`
    *         if the buffer is invalid.
    */
    template <typename Tp>
    Tp* GetThreadData(const THREAD_ID id = THIS_THREAD_ID)
    {
        Buffer buffer = GetThreadBuffer(id);

        if (!buffer.IsValid())
        {
            MAGE_ADD_ERROR_STRING(m_ctx, "buffer invalid.");
            return MI_NULL;
        }

        return reinterpret_cast<Tp*>(buffer.m_data);
    }

    /**
     * @brief Returns the size of the buffer.
     *
     * @return The size of the buffer in bytes.
     */
    MI_S32 GetBufferSize() const
    {
        return m_buffer_size;
    }

    /**
     * @brief Returns the memory type of the buffer.
     *
     * @return The memory type of the buffer.
     */
    MI_S32 GetMemType() const
    {
        return m_mem_type;
    }

private:
    struct Node
    {
        Node() : next(MI_NULL)
        {}

        Node(const THREAD_ID id, const Buffer &buffer, Node *next = MI_NULL)
             : thread_id(id), buffer(buffer), next(next)
        {}

        THREAD_ID thread_id;
        Buffer    buffer;
        Node      *next;
    };

    Context    *m_ctx;         // The associated context.
    MI_S32     m_buffer_size; // The size of the each buffer.
    MI_S32     m_mem_type;    // The memory type.
#if !defined(MAGE_BUILD_XPLORER)
    std::mutex m_mutex;       // The mutex for m_last_node.
#endif // MAGE_BUILD_XPLORER
    Node       m_first_node;  // Sentinel node for the Node linked list.
    Node       *m_last_node;   // Pointer to the last node in the Node linked list.
};

}
#endif // MAGE_RUNTIME_UTILS_HOST_THREAD_BUFFER_HPP__