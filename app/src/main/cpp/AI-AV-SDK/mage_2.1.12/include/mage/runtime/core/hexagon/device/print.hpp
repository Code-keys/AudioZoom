#ifndef MAGE_RUNTIME_CORE_HEXAGON_DEVICE_PRINT_HPP__
#define MAGE_RUNTIME_CORE_HEXAGON_DEVICE_PRINT_HPP__

#include "mage/runtime/core/types.h"
#include "mage/runtime/core/hexagon/comm.hpp"

#include <string>

#define FARF_HIGH        1
#include "HAP_farf.h"
#include "hexagon_types.h"

namespace mage
{

template <typename Tp>
MAGE_INLINE MI_VOID Q6_vprint_V(HVX_Vector v, MI_S32 id = 0, MI_S32 num_per_line = 8)
{
    Tp *p = (Tp*)(&v);

    FARF(HIGH, "********* %d start ***********\n", id);

    std::string line;
    MI_S32 total_num = MAGE_HVLEN / sizeof(Tp);
    for (MI_S32 i = 0; i < total_num; i++)
    {
        line += std::to_string(p[i]) + " | ";
        if ((i + 1) % num_per_line == 0)
        {
            FARF(HIGH, "%s\n", line.c_str());
            line.clear();
        }
    }

    FARF(HIGH, "********* %d end ***********\n", id);
}

} // namespace mage

#endif // MAGE_RUNTIME_CORE_HEXAGON_DEVICE_PRINT_HPP__