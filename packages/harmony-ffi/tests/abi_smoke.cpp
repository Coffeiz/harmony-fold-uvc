#include "fold_uvc.h"

int main() {
    return fold_uvc_yuy2_slot_bytes(1920, 1080) == 4147200 &&
                   fold_uvc_yuy2_slot_bytes(1919, 1080) == 0
               ? 0
               : 1;
}
