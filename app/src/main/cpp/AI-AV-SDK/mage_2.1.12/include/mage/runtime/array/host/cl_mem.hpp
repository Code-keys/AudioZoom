#ifndef MAGE_RUNTIME_ARRAY_HOST_CL_MEM_HPP__
#define MAGE_RUNTIME_ARRAY_HOST_CL_MEM_HPP__

#include "mage/runtime/mat.h"
#include "mage/runtime/opencl/cl_runtime.hpp"

/**
 * @defgroup runtime Runtime
 * @{
 *      @defgroup array Array
 *      @{
 *          @defgroup clmem_class CLMem Class
 *      @}
 * @}
*/

namespace mage
{

/**
 * @addtogroup clmem_class
 * @{
*/

/**
 * @brief Enumeration class representing synchronization types for OpenCL memory operations.
 */
enum class CLMemSyncType
{
    INVALID = 0, /*!< An invalid synchronization type. */
    WRITE,       /*!< Synchronization for write operations on OpenCL memory. */
    READ         /*!< Synchronization for read operations on OpenCL memory. */
};

MAGE_INLINE std::string GetCLMemSyncTypeToString(CLMemSyncType m_type)
{
    std::string cl_mem_sync_str = "INVALID";

    switch (m_type)
    {
        case CLMemSyncType::WRITE:
        {
            cl_mem_sync_str = "WRITE";
            break;
        }
        case CLMemSyncType::READ:
        {
            cl_mem_sync_str = "READ";
            break;
        }
        default:
        {
            break;
        }
    }

    return cl_mem_sync_str;
}

MAGE_INLINE std::string CLMemFlagToString(cl_mem_flags cl_flags)
{
    std::string cl_mem_flag_str = "INVALID";

    switch (cl_flags)
    {
        case CL_MEM_READ_ONLY:
        {
            cl_mem_flag_str = "CL_MEM_READ_ONLY";
            break;
        }
        case CL_MEM_WRITE_ONLY:
        {
            cl_mem_flag_str = "CL_MEM_WRITE_ONLY";
            break;
        }
        case CL_MEM_READ_WRITE:
        {
            cl_mem_flag_str = "CL_MEM_READ_WRITE";
            break;
        }
        default:
        {
            break;
        }
    }

    return cl_mem_flag_str;
}

MAGE_INLINE std::string CLChannelOrderToString(cl_channel_order cl_ch_order)
{
    std::string ch_order_str = "INVALID";

    switch (cl_ch_order)
    {
        case CL_R:
        {
            ch_order_str = "CL_R";
            break;
        }
        case CL_A:
        {
            ch_order_str = "CL_A";
            break;
        }
        case CL_RG:
        {
            ch_order_str = "CL_RG";
            break;
        }
        case CL_RA:
        {
            ch_order_str = "CL_RA";
            break;
        }
        case CL_RGB:
        {
            ch_order_str = "CL_RGB";
            break;
        }
        case CL_RGBA:
        {
            ch_order_str = "CL_RGBA";
            break;
        }
        case CL_BGRA:
        {
            ch_order_str = "CL_BGRA";
            break;
        }
        case CL_ARGB:
        {
            ch_order_str = "CL_ARGB";
            break;
        }
        default:
        {
            break;
        }
    }

    return ch_order_str;
}

/**
 * @brief Parameter class used to config the properties of the OpenCL's buffer or image object.
 */
class MAGE_EXPORTS CLMemParam
{
public:
    /**
     * @brief Default constructor. Initializes with an invalid memory type.
     */
    CLMemParam() : m_type(CLMemType::INVALID)
    {
        memset(&m_param, 0, sizeof(m_param));
    }

    /**
     * @brief Constructor for buffer memory type.
     *
     * @param cl_flags OpenCL memory flags.
     */
    CLMemParam(cl_mem_flags cl_flags) : m_type(CLMemType::BUFFER)
    {
        m_param.buffer.cl_flags = cl_flags;
    }

    /**
     * @brief Constructor for 2D image memory type.
     *
     * @param cl_flags OpenCL memory flags.
     * @param cl_ch_order OpenCL image channel order.
     * @param is_norm Flag indicating normalization.
     */
    CLMemParam(cl_mem_flags cl_flags, cl_channel_order cl_ch_order, MI_BOOL is_norm = MI_FALSE)
               : m_type(CLMemType::IMAGE2D)
    {
        m_param.image2d.cl_flags    = cl_flags;
        m_param.image2d.cl_ch_order = cl_ch_order;
        m_param.image2d.is_norm     = is_norm;
    }

    /**
     * @brief Constructor for 3D image memory type.
     *
     * @param cl_flags OpenCL memory flags.
     * @param cl_ch_order OpenCL image channel order.
     * @param depth Depth of the 3D image.
     * @param is_norm Flag indicating normalization.
     */
    CLMemParam(cl_mem_flags cl_flags, cl_channel_order cl_ch_order, MI_S32 depth, MI_BOOL is_norm = MI_FALSE)
               : m_type(CLMemType::IMAGE3D)
    {
        m_param.image3d.cl_flags    = cl_flags;
        m_param.image3d.cl_ch_order = cl_ch_order;
        m_param.image3d.depth       = depth;
        m_param.image3d.is_norm     = is_norm;
    }

    /**
     * @brief Destructor. Resets the memory type and parameters.
     */
    ~CLMemParam()
    {
        m_type = CLMemType::INVALID;
        memset(&m_param, 0, sizeof(m_param));
    }

    MAGE_EXPORTS friend std::ostream& operator<<(std::ostream &os, const CLMemParam &cl_mem_param)
    {
        os << "cl type:" << std::endl
           << "  |- type           : " << CLMemTypeToString(cl_mem_param.m_type) << std::endl;

        switch (cl_mem_param.m_type)
        {
            case CLMemType::BUFFER:
            {
                os << "  |- mem_flag       : " << CLMemFlagToString(cl_mem_param.m_param.buffer.cl_flags)  << std::endl;
                break;
            }
            case CLMemType::IMAGE2D:
            {
                os << "  |- mem_flag       : " << CLMemFlagToString(cl_mem_param.m_param.image2d.cl_flags)  << std::endl
                   << "  |- cl_ch_order    : " << CLChannelOrderToString(cl_mem_param.m_param.image2d.cl_ch_order) << std::endl
                   << "  |- is_norm        : " << cl_mem_param.m_param.image2d.is_norm << std::endl;
                break;
            }
            case CLMemType::IMAGE3D:
            {
                os << "  |- mem_flag       : " << CLMemFlagToString(cl_mem_param.m_param.image3d.cl_flags)  << std::endl
                   << "  |- cl_ch_order    : " << CLChannelOrderToString(cl_mem_param.m_param.image3d.cl_ch_order) << std::endl
                   << "  |- is_norm        : " << cl_mem_param.m_param.image3d.is_norm << std::endl
                   << "  |- depth          : " << cl_mem_param.m_param.image3d.depth << std::endl;
                break;
            }
            default:
            {
                break;
            }
        }

        return os;
    }

    MI_BOOL operator==(const CLMemParam &param) const
    {
        if (m_type != param.m_type)
        {
            return MI_FALSE;
        }

        switch (m_type)
        {
            case CLMemType::BUFFER:
            {
                return (m_param.buffer.cl_flags == param.m_param.buffer.cl_flags);
            }
            case CLMemType::IMAGE2D:
            {
                return (m_param.image2d.cl_flags    == param.m_param.image2d.cl_flags &&
                        m_param.image2d.cl_ch_order == param.m_param.image2d.cl_ch_order &&
                        m_param.image2d.is_norm     == param.m_param.image2d.is_norm);
            }
            case CLMemType::IMAGE3D:
            {
                return (m_param.image3d.cl_flags    == param.m_param.image3d.cl_flags &&
                        m_param.image3d.cl_ch_order == param.m_param.image3d.cl_ch_order &&
                        m_param.image3d.is_norm     == param.m_param.image3d.is_norm &&
                        m_param.image3d.depth       == param.m_param.image3d.depth);
            }
            case CLMemType::INVALID:
            {
                return MI_TRUE;
            }
        }

        return MI_FALSE;
    }

    std::string ToString()
    {
        std::stringstream sstream;
        sstream << *this;
        return sstream.str();
    }

public:
    CLMemType m_type;

    union Param
    {
        struct BufferParam
        {
            cl_mem_flags cl_flags;
        } buffer;

        struct Image2DParam
        {
            cl_mem_flags     cl_flags;
            cl_channel_order cl_ch_order;
            MI_BOOL          is_norm;
        } image2d;

        struct Image3DParam
        {
            cl_mem_flags     cl_flags;
            cl_channel_order cl_ch_order;
            MI_BOOL          is_norm;
            size_t           depth;
        } image3d;
    } m_param;
};

/**
 * @brief OpenCL Memory (Buffer/Image2d/Image3d) class.
 *
 * This class can create a new OpenCL memory object, such as buffers, image2d and image3d. It can also initialize
 * the above memmory objects with the existing buffer, and that is to say that the existing `Mat` or `CLMem` object can be
 * used to initialize a new `CLMem` object.
 */
class MAGE_EXPORTS CLMem : public Array
{
public:
    /**
     * @brief Default constructor for creating an empty CLMem object with no associated memory.
     */
    CLMem();

    /**
     * @brief Constructor for CLMem with specified parameters.
     *
     * Creates a CLMem object with the provided context, OpenCL memory parameters, element type,
     * dimensions, and optional strides.
     *
     * @param ctx The pointer to the Context object.
     * @param cl_param The OpenCL memory parameters.
     * @param elem_type The element type of the CLMem.
     * @param sizes The dimensions of the CLMem.
     * @param strides The strides of the CLMem, default is Sizes().
     */
    CLMem(Context *ctx, const CLMemParam &cl_param, ElemType elem_type, const Sizes3 &sizes, const Sizes &strides = Sizes());

    /**
     * @brief Constructor for CLMem with specified buffer.
     *
     * Creates a CLMem object with the provided context, OpenCL memory parameters, element type,
     * dimensions, associated buffer, and optional strides.
     *
     * @param ctx The pointer to the Context object.
     * @param cl_param The OpenCL memory parameters.
     * @param elem_type The element type of the CLMem.
     * @param sizes The dimensions of the CLMem.
     * @param buffer The buffer to be associated with the CLMem.
     * @param strides The strides of the CLMem, default is Sizes().
     */
    CLMem(Context *ctx, const CLMemParam &cl_param, ElemType elem_type, const Sizes3 &sizes, const Buffer &buffer, const Sizes &strides = Sizes());

    /**
     * @brief Copy constructor for CLMem with a shallow copy of another CLMem object.
     *
     * Creates a new CLMem object by copying the contents of an existing CLMem object.
     *
     * @param mat The CLMem object to be copied.
     */
    CLMem(const CLMem &mat);

    /**
     * @brief Assignment operator for CLMem with a shallow copy of another CLMem object.
     *
     * Assigns the contents of another CLMem object to this object.
     *
     * @param mat The CLMem object to be assigned.
     *
     * @return Reference to the assigned CLMem object.
     */
    CLMem& operator=(const CLMem &mat);

    /**
     * @brief Destructor for CLMem.
     *
     * Releases the resources associated with the CLMem object.
     */
    ~CLMem();

    /**
     * @brief Release the CLMem resources.
     *
     * Deallocates the OpenCL memory and releases associated resources.
     */
    MI_VOID Release() override;

    /**
     * @brief Create a CLMem object from an Array, such as `Mat` object or `CLMem` object.
     *
     * If the type of the input array is `CLMem`, input CLMem must match the declared CLMemParam, if matched, return the input CLMem,
     * otherwise, an empty CLMem object will be returned. (CLMem conversion is not supported for now.)
     * If the type of the input array is `Mat`, a new CLMem object is constructed with the buffer of the input array.
     *
     * @param ctx The pointer to the Context object.
     * @param array The input Array.
     * @param cl_param The OpenCL memory parameters.
     *
     * @return A new CLMem object created from the input Array.
     */
    static CLMem FromArray(Context *ctx, const Array &array, const CLMemParam &cl_param = CLMemParam());

    /**
     * @brief Check if the CLMem object is valid.
     *
     * Verifies whether the CLMem object is properly initialized and associated with valid OpenCL memory.
     *
     * @return MI_TRUE if the CLMem is valid, MI_FALSE otherwise.
     */
    MI_BOOL IsValid() const override;

    /**
     * @brief Display information about the CLMem object.
     *
     * Prints information such as OpenCL memory type, dimensions, element type, and associated buffer (if any).
     */
    MI_VOID Show() const override;

    /**
    * @brief Dumps the CLMem contents to a file in binary format.
    *
    * This method dumps the CLMem contents to a file specified by fname.
    *
    * @param fname The name of the file to write the CLMem dump.
    */
    MI_VOID Dump(const std::string &fname) const override;

    /**
     * @brief Synchronize the CLMem with a specified synchronization type.
     *
     * Ensures proper synchronization of the CLMem object with the specified synchronization type.
     * This function is crucial for maintaining data consistency across different OpenCL devices
     * or host memory.
     *
     * @param cl_sync_type The synchronization type.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status
     */
    Status Sync(CLMemSyncType cl_sync_type);

    /**
     * @brief use fname data to fill cl memory object.
     *
     * Ensures proper synchronization of the CLMem object with the specified synchronization type.
     * This function is crucial for maintaining data consistency across different OpenCL devices
     * or host memory.
     *
     * @param cl_sync_type The synchronization type.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status
     */
    Status Load(const std::string &fname);

    /**
     * @brief Get a pointer to the underlying OpenCL memory with a specified type.
     *
     * Provides a convenient way to obtain a typed pointer to the underlying OpenCL memory.
     *
     * @tparam Tp The desired type of the pointer.
     *
     * @return A pointer to the OpenCL memory with the specified type.
     */
    template<typename Tp>
    Tp* GetCLMemPtr() const
    {
        return reinterpret_cast<Tp*>(m_data);
    }

    /**
     * @brief Get a reference of the underlying OpenCL memory with a specified type.
     *
     * @tparam Tp The desired data type of the reference.
     *
     * @return A reference of the OpenCL memory with the specified type.
     */
    template<typename Tp>
    Tp& GetCLMemRef() const
    {
        return *(reinterpret_cast<Tp*>(m_data));
    }

    /**
    * @brief Get the OpenCL memory parameters associated with the operation.
    *
    * @return Constant reference to the CLMemParam object.
    */
    const CLMemParam& GetCLMemParam() const
    {
        return m_cl_param;
    }

    /**
     * @brief Get the number of channel for a specified OpenCL channel order.
     *
     * Determines the number of channel based on the given OpenCL channel order.
     *
     * @param cl_ch_order The OpenCL channel order.
     *
     * @return The number of channel.
     */
    static MI_S32 GetCLImageChannelNum(cl_channel_order cl_ch_order);

    /**
     * @brief Get the OpenCL channel data type for a specified element type and normalization flag.
     *
     * Determines the OpenCL channel data type based on the element type and normalization flag.
     *
     * @param elem_type The element type.
     * @param is_norm Flag indicating whether normalization is applied.
     *
     * @return The OpenCL channel data type.
     */
    static cl_channel_type GetCLImageChannelDataType(ElemType elem_type, MI_BOOL is_norm = MI_FALSE);

    /**
     * @brief Get the width of an OpenCL image with a specified element count and channel order.
     *
     * Determines the width of an OpenCL image based on the element count and channel order.
     *
     * @param elem_count The element count.
     * @param cl_ch_order The OpenCL channel order.
     *
     * @return The width of the OpenCL image.
     */
    static size_t GetCLImageWidth(MI_S32 elem_count, cl_channel_order cl_ch_order);

private:
    friend class CLMemHelper;

    /**
    * @brief Clears the content of the CLMem.
    *
    * This method is used to reset properties of member vaiables.
    */
    MI_VOID Clear();

    /**
     * @brief Initialize the CLMem object.
     *
     * Initializes the CLMem object based on its parameters and the member variable m_buffer.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    Status InitCLMem();

    /**
     * @brief Initialize the Buffer OpenCL memory of CLMem object.
     *
     * Initializes the CLMem object based on its parameters and the member variable m_buffer.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    Status InitCLBuffer();

    /**
     * @brief Initialize the Image2d OpenCL memory of CLMem object.
     *
     * Initializes the CLMem object based on its parameters and the member variable m_buffer.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    Status InitCLImage2D();

    /**
     * @brief Initialize the Image3d OpenCL memory of CLMem object.
     *
     * Initializes the CLMem object based on its parameters and the member variable m_buffer.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    Status InitCLImage3D();

    /**
     * @brief Create the OpenCL memory object.
     *
     * Creates the OpenCL memory object based on its initialized parameters.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    Status CreateCLMem();

    /**
     * @brief Create the Buffer OpenCL memory object.
     *
     * Creates the Buffer OpenCL memory object based on its initialized parameters.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    Status CreateCLBuffer();

    /**
     * @brief Create the Image2d OpenCL memory object.
     *
     * Creates the Image2d OpenCL memory object based on its initialized parameters.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    Status CreateCLImage2D();

    /**
     * @brief Create the Image3d OpenCL memory object.
     *
     * Creates the Image3d OpenCL memory object based on its initialized parameters.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    Status CreateCLImage3D();

    /**
     * @brief Synchronize data between the OpenCL devices and host.
     *
     * Synchronize data between the OpenCL memory object(m_data) and the host data(m_buffer.m_data).
     *
     * @param cl_sync_type The synchronization type.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status
     */
    Status MapSync(CLMemSyncType cl_sync_type);

    /**
     * @brief Synchronize data between user buffer and internal buffer in host-side.
     *
     * Synchronize data between user buffer and internal buffer allocated when roi_offset is
     * not aligned for qcom platform.
     *
     * @param cl_sync_type The synchronization type.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status
     */
    Status DuplicateSync(CLMemSyncType cl_sync_type);

    /**
     * @brief Get internal buffer allocated avoidding user roi-buffer not aligned.
     *
     * Get internal buffer allocated when roi_offset is not aligned for qcom
     * platform.
     *
     * @return Internal buffer if successful, else empty buffer
     */
    Buffer GetDupBuffer();

    /**
     * @brief Free internal buffer allocated avoidding user roi-buffer not aligned.
     *
     * Free internal buffer allocated when roi_offset is not aligned for qcom platform.
     */
    MI_VOID FreeDupBuffer();

private:
    CLMemParam m_cl_param;                          /*!< OpenCL memory parameters for the CLMem. */
    CLMemSyncMethod m_cl_sync_method;               /*!< Synchronization method for the CLMem. */
    void *m_data;                                   /*!< Pointer the OpenCL memory object. */

    std::shared_ptr<CLRuntime> m_cl_rt;             /*!< Shared pointer to the OpenCL runtime. */
    std::shared_ptr<cl::CommandQueue> m_cl_cmd;     /*!< Shared pointer to the OpenCL command queue. */
};

/**
 * @brief OpenCL Memory class, create sub buffer from parent CLMem.
 *
 * This class can create new OpenCL memory object, which can be used for create sub buffer of the parent CLMem.
 */
class MAGE_EXPORTS CLMemHelper
{
public:
    /**
     * @brief Default constructor for creating an empty CLMemHelper object with no associated memory.
     */
    CLMemHelper();

    /**
     * @brief Constructor for CLMemHelper with specified parameters.
     *
     * Creates a CLMemHelper object with the provided context, host buffer, cl_param.
     *
     * @param ctx The pointer to the Context object.
     * @param buffer The buffer to be associated with the CLMemHelper.
     * @param cl_param The OpenCL memory parameters.
     */
    CLMemHelper(Context *ctx, const Buffer &buffer, const CLMemParam &cl_param = CLMemParam(CL_MEM_READ_WRITE));

    /**
     * @brief Constructor for CLMemHelper with specified parameters.
     *
     * Creates a CLMemHelper object with the provided context, Mat, cl_param.
     *
     * @param ctx The pointer to the Context object.
     * @param mat The Mat to be associated with the CLMemHelper.
     * @param cl_param The OpenCL memory parameters.
     */
    CLMemHelper(Context *ctx, const Mat &mat,  const CLMemParam &cl_param = CLMemParam(CL_MEM_READ_WRITE));

    /**
     * @brief Constructor for CLMemHelper with specified parameters.
     *
     * Creates a CLMemHelper object with the provided CLMem object, copy the cl::buffer to CLMemHelper.
     *
     * @param cl_mem The CLMem to be associated with the CLMemHelper, CLMemHelper use the CLMem's cl::buffer pointer.
     */
    CLMemHelper(const CLMem &cl_mem);

    /**
     * @brief Copy constructor for CLMemHelper with a shallow copy of another CLMemHelper object.
     *
     * Creates a new CLMemHelper object by copying the contents of an existing CLMemHelper object.
     *
     * @param cl_mem_helper The CLMemHelper object to be copied.
     */
    CLMemHelper(const CLMemHelper &cl_mem_helper);

    /**
     * @brief Assignment operator for CLMemHelper with a shallow copy of another CLMemHelper object.
     *
     * Assigns the contents of another CLMemHelper object to this object.
     *
     * @param sub_cl_mem The CLMemHelper object to be assigned.
     *
     * @return Reference to the assigned CLMemHelper object.
     */
    CLMemHelper& operator=(const CLMemHelper &cl_mem_helper);

    /**
     * @brief Destructor for CLMemHelper.
     *
     * Releases the resources associated with the CLMemHelper object.
     */
    ~CLMemHelper();

    /**
     * @brief Release the CLMemHelper resources.
     *
     * Deallocates the OpenCL memory and releases associated resources.
     */
    MI_VOID Release();

    /**
     * @brief Check if the CLMemHelper object is valid.
     *
     * Verifies whether the CLMemHelper object is properly initialized and associated with valid OpenCL memory.
     *
     * @return MI_TRUE if the CLMemHelper is valid, MI_FALSE otherwise.
     */
    MI_BOOL IsValid() const;

    /**
     * @brief Creates a CLMem object with the provided OpenCL memory parameters, offset, element type and dimensions.
     *
     * only support 1D sub buffer and offset for now.
     *
     * @param cl_param The OpenCL memory parameters.
     * @param elem_type The element type of sub ClMem.
     * @param sizes The dimensions of the sub CLMem.
     * @param strides The strides of the sub CLMem, default is Sizes().
     * @param offset The offset of sub CLMem, it must less or equal than parent cl_mem's total bytes and align with GetCLAddrAlignSize().
     *               if the offset isn'ted set sub CLMem will be created use the offset stored in CLMemHeloper, it is often the end of last sbu CLMem.
     */
    CLMem CreateCLSubMem(const CLMemParam &cl_param, ElemType elem_type, const Sizes3 &sizes, const Sizes &strides = Sizes(), MI_S32 offset = 0);

    /**
     * @brief Gets the reference count of the array.
     *
     * @return Reference count of the CLMemHelper.
     */
    MI_S32 GetRefCount() const;

    /**
     * @brief Display information about the CLMemHelper object.
     *
     * Prints information such as cl_buffer, refcount, total bytes, cl_param and cl_sync_method.
     */
    MI_VOID Show() const;

    /**
     * @brief Get a pointer to the underlying OpenCL memory with a cl::Buffer type.
     *
     * Provides a convenient way to obtain a typed pointer to the underlying OpenCL memory.
     *
     * @return A pointer to the OpenCL memory with the cl::Buffer type.
     */
    cl::Buffer* GetCLBufferPtr() const
    {
        return m_cl_buffer;
    }

    /**
     * @brief Get a reference of the underlying OpenCL memory with a cl::Buffer type.
     *
     * @tparam Tp The desired data type of the reference.
     *
     * @return A reference of the OpenCL memory with the cl::Buffer type.
     */
    cl::Buffer& GetCLBufferRef() const
    {
        return *(m_cl_buffer);
    }

    /**
    * @brief Get the OpenCL memory parameters associated with the operation.
    *
    * @return Constant reference to the CLMemParam object.
    */
    const CLMemParam& GetCLMemParam() const
    {
        return m_cl_param;
    }

    /**
    * @brief Get the offset of sub CLMem will be created.
    *
    * @return offset stored in the CLMemHelper.
    */
    MI_S64 GetOffset() const
    {
        return m_offset;
    }

private:
    /**
     * @brief Initializes the reference count.
     *
     * @return Status::OK if successful; otherwise, an appropriate error status.
     */
    Status InitRefCount();

    /**
     * @brief Adds to the reference count.
     *
     * @param num Number to add to the reference count.
     * @return Updated reference count.
     */
    MI_S32 AddRefCount(MI_S32 num) const;

    /**
    * @brief Clears the content of the CLMem.
    *
    * This method is used to reset properties of member vaiables.
    */
    MI_VOID Clear();

private:
    Context    *m_ctx;                              /*!< The pointer to the Context object. */
    cl::Buffer *m_cl_buffer;                        /*!< Pointer the OpenCL buffer object. */
    MI_S32     *m_refcount;                         /*!< Reference count for managing Opencl buffer's memory. */

    MI_S64 m_offset;                                /*!< offset of next sub Opencl buffer. */
    MI_S64 m_total_bytes;                           /*!< Total number of bytes occupied by the Opencl buffer. */
    Buffer m_buffer;                                /*!< Buffer object associated with the CLMemHelper. */
    CLMemParam m_cl_param;                          /*!< OpenCL memory parameters for the CLMemHelper. */
    CLMemSyncMethod m_cl_sync_method;               /*!< Synchronization method for the CLMemHelper. */
    std::shared_ptr<CLRuntime> m_cl_rt;             /*!< Shared pointer to the OpenCL runtime. */
    std::shared_ptr<cl::CommandQueue> m_cl_cmd;     /*!< Shared pointer to the OpenCL command queue. */
};

/**
 * @}
*/

} // namespace mage

#endif // MAGE_RUNTIME_ARRAY_HOST_CL_MEM_HPP__
