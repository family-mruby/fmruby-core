/* Host stand-in for the IDF sdkconfig.h that fmrb_attr.h includes: the test
   builds as the linux target (-DCONFIG_IDF_TARGET_LINUX), where the
   placement attributes expand to nothing. */
#pragma once
