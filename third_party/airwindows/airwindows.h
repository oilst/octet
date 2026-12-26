// Four effects of Airwindows by Chris Johnson (F10). LICENSE has the licence.
//
// The other files with the name of an effect are exact copies from the folder plugins/LinuxVST/src of
// https://github.com/airwindows/airwindows, version 2b01569fde968f0ff7cd6c8caa0cbb5bea7eff89. Do not change
// them. Each effect has its own namespace here, because all of them use the same global names.
#pragma once
#include "audioeffectx.h"

namespace airwindows::tape {
#include "ToTape8.h"
}
namespace airwindows::mixer {
#include "Mackity.h"
}
namespace airwindows::drift {
#include "Galactic.h"
}
namespace airwindows::hall {
#include "Verbity2.h"
}
