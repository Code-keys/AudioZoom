#ifndef MAGE_RUNTIME_MEMORY_ALLOCATOR_HPP__
#define MAGE_RUNTIME_MEMORY_ALLOCATOR_HPP__

#include "mage/runtime/core.h"

#include <iostream>
#include <sstream>
#include <string>

/**
 * @defgroup runtime Runtime
 * @{
 *    @defgroup memory Memory
 * @}
 */

/**
 * @addtogroup memory
 * @{
 */

/**
 * @brief Invalid memory type.
*/
#define MAGE_MEM_INVALID            (0)

/**
 * @brief Heap memory type.
*/
#define MAGE_MEM_HEAP               (1)

/**
 * @brief DMA buffer heap memory type.
*/
#define MAGE_MEM_DMA_BUF_HEAP       (2)

/**
 * @brief SVM (Shared Virtual Memory) memory type.
*/
#define MAGE_MEM_SVM                (3)

/**
 * @brief VTCM (Vector Tightly Coupled Memory) memory type.
*/
#define MAGE_MEM_VTCM               (4)

/**
 * @brief Reserved memory type.
*/
#define MAGE_MEM_RESERVE            (255)

/**
 * @brief Default memory type used.
 */
#if defined(MAGE_BUILD_ANDROID)
#  define MAGE_MEM_DEFAULT                  MAGE_MEM_DMA_BUF_HEAP
#else
#  define MAGE_MEM_DEFAULT                  MAGE_MEM_HEAP
#endif

/**
 * @}
 */

namespace mage
{
/**
 * @addtogroup memory
 * @{
 */

MAGE_INLINE std::string MemTypeToString(const MI_S32 mem_type)
{
    if (mem_type == MAGE_MEM_INVALID)
    {
        return "Invalid Buffer";
    }
    if (mem_type == MAGE_MEM_HEAP)
    {
        return "Heap Buffer";
    }
    if (mem_type == MAGE_MEM_DMA_BUF_HEAP)
    {
        return "DMA Buffer";
    }
    if (mem_type == MAGE_MEM_SVM)
    {
        return "SVM";
    }
    if (mem_type == MAGE_MEM_VTCM)
    {
        return "VTCM";
    }

    if (mem_type <= MAGE_MEM_RESERVE)
    {
        return "User Defined Buffer";
    }

    return "Illegal Buffer Type";
}

/**
 * @brief Memory Buffer Class.
 *
 * The `Buffer` class encapsulates the concept of a memory buffer, providing comprehensive information about its type,
 * capacity, size, data, origin, and property. Buffers are fundamental in managing memory, particularly in scenarios
 * involving memory-intensive operations such as image processing or data manipulation. This class facilitates the
 * construction, destruction, comparison, resizing, and extraction of key information related to memory buffers.
 */
class MAGE_EXPORTS Buffer
{
public:
    /**
     * @brief Default constructor for Buffer.
     */
    Buffer() : m_type(MAGE_MEM_INVALID), m_capacity(0), m_size(0),
               m_data(MI_NULL), m_origin(MI_NULL), m_property(0)
    {}

    /**
     * @brief Parameterized constructor for Buffer.
     *
     * @param type The type of the buffer.
     * @param capacity The capacity of the buffer.
     * @param size The size of the buffer.
     * @param data A pointer to the data of the buffer.
     * @param origin A pointer to the origin of the buffer.
     * @param property Zero indicates heap, negative means error, otherwise dma-buf fd.
     */
    Buffer(MI_S32 type, MI_S64 capacity, MI_S64 size,
           MI_VOID *data, MI_VOID *origin, MI_S32 property)
           : m_type(type), m_capacity(capacity), m_size(size),
             m_data(data), m_origin(origin), m_property(property)
    {}

    /**
     * @brief Destructor for Buffer.
     */
    ~Buffer()
    {
        Clear();
    }

    MAGE_EXPORTS friend std::ostream& operator<<(std::ostream &os, const Buffer &buffer)
    {
         os << "Buffer:" << std::endl
            << "  |- type           : " << MemTypeToString(buffer.m_type)  << std::endl
            << "  |- capacity       : " << buffer.m_capacity               << std::endl
            << "  |- size           : " << buffer.m_size                   << std::endl
            << "  |- data           : " << buffer.m_data                   << std::endl
            << "  |- origin         : " << buffer.m_origin                 << std::endl
            << "  |- property       : " << buffer.m_property               << std::endl;

        return os;
    }

    /**
     * @brief Converts the Buffer to a string representation.
     *
     * @return The string representation of the Buffer.
     */
    std::string ToString()
    {
        std::ostringstream ss;
        ss << (*this);
        return ss.str();
    }

    /**
     * @brief Copy constructor for Buffer.
     *
     * @param buffer The Buffer instance to copy.
     */
    Buffer(const Buffer &buffer)
    {
        m_type     = buffer.m_type;
        m_capacity = buffer.m_capacity;
        m_size     = buffer.m_size;
        m_data     = buffer.m_data;
        m_origin   = buffer.m_origin;
        m_property = buffer.m_property;
    }

    /**
     * @brief Assignment operator for Buffer.
     *
     * @param buffer The Buffer instance to assign.
     *
     * @return Reference to the assigned Buffer.
     */
    Buffer& operator=(const Buffer &buffer)
    {
        m_type     = buffer.m_type;
        m_capacity = buffer.m_capacity;
        m_size     = buffer.m_size;
        m_data     = buffer.m_data;
        m_origin   = buffer.m_origin;
        m_property = buffer.m_property;

        return *this;
    }

    /**
     * @brief Equality operator for Buffer.
     *
     * @param buffer0 The first Buffer to compare.
     * @param buffer1 The second Buffer to compare.
     *
     * @return `MI_TRUE` if the Buffers are equal, `MI_FALSE` otherwise.
     */
    MAGE_EXPORTS friend MI_BOOL operator==(const Buffer &buffer0, const Buffer &buffer1)
    {
        if (buffer0.m_type     == buffer1.m_type &&
            buffer0.m_capacity == buffer1.m_capacity &&
            buffer0.m_size     == buffer1.m_size &&
            buffer0.m_data     == buffer1.m_data &&
            buffer0.m_origin   == buffer1.m_origin &&
            buffer0.m_property == buffer1.m_property)
        {
            return MI_TRUE;
        }
        return MI_FALSE;
    }

    /**
     * @brief Get the offset of the buffer data from the origin.
     *
     * @return The offset.
     */
    MI_S32 GetOffset() const
    {
        MI_S32 offset = reinterpret_cast<MI_UPTR_T>(m_data) - reinterpret_cast<MI_UPTR_T>(m_origin);
        return offset;
    }

    /**
     * @brief Resize the buffer.
     *
     * @param size The shrinked size for resizing.
     * @param relative_offset The relative offset to current data pointer(m_data), not origin pointer(m_origin) (default is 0).
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    Status Resize(MI_S32 size, MI_S32 relative_offset = 0)
    {
        m_data = reinterpret_cast<MI_U8*>(m_data) + relative_offset;
        m_size = size;
        return Status::OK;
    }

    /**
     * @brief Crop the buffer.
     *
     * @param offset The offset to current data pointer(m_data), not origin pointer(m_origin) (default is 0).
     *
     * @return A valid Buffer if successful; otherwise, an empty Buffer.
     */
    Buffer Crop(MI_S32 offset)
    {
        MI_U8 *data = reinterpret_cast<MI_U8*>(m_data) + offset;
        MI_S64 size = m_capacity - (data - reinterpret_cast<MI_U8*>(m_origin));
        if (size <= 0)
        {
            return Buffer();
        }

        Buffer buffer(m_type, m_capacity, size, data, m_origin, m_property);

        return buffer;
    }

    /**
     * @brief Crop the buffer.
     *
     * @param offset The offset to the last buffer's data pointer(m_data), not origin pointer(m_origin) (default is 0).
     *
     * example: std::vector<Buffer> buffer_dst = buffer_src.Crop({100, 200, 300});
     *          buffer_dst[0].m_data = buffer_src.m_data + 100;
     *          buffer_dst[1].m_data = buffer_dst[0].m_data + 200;
     *          buffer_dst[2].m_data = buffer_dst[1].m_data + 300;
     *
     * @return Buffer vector if successful.
     */
    std::vector<Buffer> Crop(std::vector<MI_S32> offsets)
    {
        std::vector<Buffer> buffers;
        MI_S32 total_offset = 0;

        for (auto offset : offsets)
        {
            total_offset += offset;
            buffers.emplace_back(Crop(total_offset));
        }

        return buffers;
    }

    /**
     * @brief Check if the buffer is valid.
     *
     * @return `MI_TRUE` if the buffer is valid, `MI_FALSE` otherwise.
     */
    MI_BOOL IsValid() const
    {
        if (MAGE_MEM_INVALID == m_type || MI_NULL == m_origin || MI_NULL == m_data || m_size <= 0)
            return MI_FALSE;

        MI_S64 offset = reinterpret_cast<MI_U8*>(m_data) - reinterpret_cast<MI_U8*>(m_origin);
        return (offset >= 0) && (m_capacity >= m_size + offset);
    }

    /**
     * @brief Clear the buffer.
     */
    MI_VOID Clear()
    {
        m_type     = MAGE_MEM_INVALID;
        m_capacity = 0;
        m_size     = 0;
        m_data     = MI_NULL;
        m_origin   = MI_NULL;
        m_property = 0;
    }

    /**
     * @brief Get data from the buffer.
     *
     * @tparam Tp The type of data to get.
     *
     * @param offset The offset for getting data (default is 0).
     *
     * @return The data.
     */
    template<typename Tp>
    Tp GetData(MI_S32 offset = 0)
    {
        if (std::is_pointer<Tp>::value)
        {
            return reinterpret_cast<Tp>(reinterpret_cast<MI_U8*>(m_data) + offset);
        }
        else
        {
            return reinterpret_cast<Tp*>(reinterpret_cast<MI_U8*>(m_data) + offset)[0];
        }
    }

    /**
     * @brief Get constant data from the buffer.
     *
     * @tparam Tp The type of constant data to get.
     *
     * @param offset The offset for getting constant data (default is 0).
     *
     * @return The constant data.
     */
    template<typename Tp>
    const Tp GetData(MI_S32 offset = 0) const
    {
        if (std::is_pointer<Tp>::value)
        {
            return reinterpret_cast<Tp>(reinterpret_cast<MI_U8*>(m_data) + offset);
        }
        else
        {
            return reinterpret_cast<Tp*>(reinterpret_cast<MI_U8*>(m_data) + offset)[0];
        }
    }

    MI_S32 m_type;      /*!< The type of the buffer. */
    MI_S64 m_capacity;  /*!< The capacity of the buffer. */
    MI_S64 m_size;      /*!< The size of the buffer. */

    MI_VOID *m_data;    /*!< A pointer to the data of the buffer. */
    MI_VOID *m_origin;  /*!< A pointer to the origin of the buffer. */
    MI_S32  m_property; /*!< Zero indicates heap, negative means error, otherwise dma-buf fd. */
};

/**
 * @brief Allocator Class.
 *
 * The `Allocator` class serves as a fundamental component in the memory management framework, offering a versatile
 * interface for memory allocation, deallocation, mapping, and unmapping. This class is designed to be a generic base
 * for implementing various memory allocation strategies, providing users with the flexibility to choose memory
 * management policies that align with specific requirements.
 *
 * Key Responsibilities:
 * - Allocate and free memory buffers.
 * - Map and unmap memory for direct access.
 *
 * @note This class is intended to be subclassed for concrete implementations of different memory allocation strategies.
 */
class MAGE_EXPORTS Allocator
{
public:
    /**
     * @brief Constructor for Allocator.
     *
     * @param type The type of the allocator.
     * @param name The name of the allocator.
     */
    Allocator(MI_S32 type, const std::string &name) : m_type(type), m_name(name)
    {
        MAGE_UNUSED(m_type);
    }

    /**
     * @brief Destructor for Allocator.
     */
    virtual ~Allocator(MI_VOID)
    {}

    /**
     * @brief Get the name of the allocator.
     *
     * @return The name of the allocator.
     */
    std::string GetName()
    {
        return m_name;
    }

    /**
     * @brief Deleted copy constructor and assignment operator.
     */
    MAGE_DISABLE_COPY_AND_ASSIGN(Allocator);

    /**
     * @brief Allocate a buffer using the allocator.
     *
     * @param size The size of the buffer to allocate.
     * @param align The alignment of the buffer (default is 0).
     *
     * @return The allocated buffer.
     */
    virtual Buffer Allocate(MI_S64 size, MI_S32 align = 0) = 0;

    /**
     * @brief Free a buffer allocated by the allocator.
     *
     * @param buffer The buffer to free.
     */
    virtual MI_VOID Free(Buffer &buffer) = 0;

    /**
     * @brief Map a buffer for access.
     *
     * @param buffer The buffer to map.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    virtual Status Map(const Buffer &buffer) = 0;

    /**
     * @brief Unmap a buffer.
     *
     * @param buffer The buffer to unmap.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    virtual Status Unmap(const Buffer &buffer) = 0;

    /**
     * @brief Judge current allocator support external memory map/unmap.
     *
     * @return MI_TRUE if support, otherwise MI_FALSE.
     */
    virtual MI_BOOL IsSupportedExternalMem()
    {
        return MI_TRUE;
    }

private:
    MI_S32 m_type;          /*!< The type of the allocator. */
    std::string m_name;     /*!< The name of the allocator. */
};

/**
 * @}
 */
} //namespace mage

#endif // MAGE_RUNTIME_MEMORY_ALLOCATOR_HPP__
