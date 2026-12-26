// The code of the four effects. See airwindows.h.
#include "airwindows.h"

namespace airwindows::tape {
#include "ToTape8.cpp"
#include "ToTape8Proc.cpp"
}
namespace airwindows::mixer {
#include "Mackity.cpp"
#include "MackityProc.cpp"
}
namespace airwindows::drift {
#include "Galactic.cpp"
#include "GalacticProc.cpp"
}
namespace airwindows::hall {
#include "Verbity2.cpp"
#include "Verbity2Proc.cpp"
}
