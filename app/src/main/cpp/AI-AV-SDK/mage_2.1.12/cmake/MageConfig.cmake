# ===================================================================================
#  The Mage CMake configuration file
#
#             ** File generated automatically, do not modify **
#
#  Usage from an external project:
#    In your CMakeLists.txt, add these lines:
#
#    find_package(Mage REQUIRED)
#    include_directories(${Mage_INCLUDE_DIRS}) # Not needed for CMake >= 2.8.11
#    target_link_libraries(YOUR_TARGET_NAME ${Mage_LIBS})
#
#    If mage is found then Mage_FOUND is set to TRUE.
#
#    This file will define the following variables:
#      - Mage_LIBS                     : The list of all imported targets for Mage modules.
#      - Mage_INCLUDE_DIRS             : The Mage include directories.
#
#    Advanced variables:
#      - Mage_ANDROID_ABI              : Mage android abi, reserve
#      - Mage_ANDROID_PLATFORM         : Mage android platrorm, reserve
#      - Mage_ENABLE_ARM82             : Mage enable ARMv8.2 support
#      - Mage_ENABLE_OPENCL            : Mage enable OpenCL support
#      - Mage_SHARED_LIBRARY           : Use Mage as shared library
#      - Mage_INSTALL_PATH             : Mage location
#      - Mage_BUILD_XPLORER            : Mage build xplorer
#      - Mage_BUILD_XTENSA             : Mage build xtensa
#
# ===================================================================================

set(Mage_ANDROID_ABI arm64-v8a)
set(Mage_ANDROID_PLATFORM android-23)
set(Mage_ENABLE_ARM82 ON)
set(Mage_ENABLE_OPENCL OFF)
set(Mage_SHARED_LIBRARY OFF)
set(Mage_BUILD_XTENSA )
set(Mage_BUILD_XPLORER )

get_filename_component(Mage_INSTALL_PATH "${CMAKE_CURRENT_LIST_DIR}/../" REALPATH)

set(Mage_INCLUDE_DIRS ${Mage_INSTALL_PATH}/include)
if(NOT EXISTS "${Mage_INCLUDE_DIRS}")
    message(FATAL_ERROR "Mage: Include directory doesn't exist: '${Mage_INCLUDE_DIRS}'. Mage installation may be broken.")
endif()
include_directories(BEFORE ${Mage_INSTALL_PATH}/include)
link_directories(BEFORE ${Mage_INSTALL_PATH}/lib)
set(Mage_LIBS mage)

if(${CMAKE_SYSTEM_NAME} MATCHES "Android")
    set(Mage_LIBS ${Mage_LIBS} log)
endif()

if(Mage_ENABLE_OPENCL)
    include_directories(BEFORE ${Mage_INSTALL_PATH}/include/3rdparty/opencl)
    if(Mage_SHARED_LIBRARY)
        set(Mage_LIBS ${Mage_LIBS} mage_opencl_library)
    endif()
endif()

if(${Mage_ENABLE_ARM82})
    if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "aarch64")
        add_compile_options(-march=armv8.2a+fp16)
    endif()
endif()
