#include "port/disk.h"

int main()
{
    // One four-byte member followed by its directory entry and trailer.
    unsigned char archive[] = {
        1, 2, 3, 4,
        4, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 'a', 0, 0, 0,
        4, 0, 0, 0
    };
    unsigned char missingMember[] = {
        4, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 'a', 0, 0, 0,
        0, 0, 0, 0
    };
    return Disk_ConvertArchive(archive, sizeof archive) &&
           !Disk_ConvertArchive(missingMember, sizeof missingMember) &&
           !Disk_ConvertArchive(archive, 0) ? 0 : 1;
}
