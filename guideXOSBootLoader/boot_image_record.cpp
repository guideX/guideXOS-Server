#include "boot_image.h"

// The 128 record bytes come from scripts/boot-image-seal.psm1, which passes the
// directory of the generated header to MSBuild as GxosBootImageRecordDir.
// Without it this is the empty record, and the bootloader refuses to boot.
namespace guideXOS {
namespace boot_image {

extern "C" const Record g_bootImageRecord = {
#if defined(GXOS_BOOT_IMAGE_RECORD)
#include "boot_image_record.generated.h"
#else
    {'G','X','O','S','-','B','O','O','T','-','I','M','A','G','E',0}, kRecordVersion, 0u, {0u, {0}}, {0u, {0}}, {0}
#endif
};

} // namespace boot_image
} // namespace guideXOS
