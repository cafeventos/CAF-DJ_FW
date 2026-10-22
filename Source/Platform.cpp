#include "Platform.h"

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

namespace cafdj::platform
{
void forceForeground (void* nativeWindowHandle)
{
   #if defined (_WIN32)
    auto hwnd = static_cast<HWND> (nativeWindowHandle);

    if (hwnd == nullptr)
        return;

    if (IsIconic (hwnd))
        ShowWindow (hwnd, SW_RESTORE);

    // Liga temporariamente a nossa fila de teclado a da janela que esta na frente;
    // assim o Windows aceita entregar o foco para nos.
    const DWORD foregroundThread = GetWindowThreadProcessId (GetForegroundWindow(), nullptr);
    const DWORD ourThread = GetCurrentThreadId();
    const bool attached = foregroundThread != 0 && foregroundThread != ourThread
                          && AttachThreadInput (foregroundThread, ourThread, TRUE);

    SetForegroundWindow (hwnd);
    BringWindowToTop (hwnd);
    SetActiveWindow (hwnd);
    SetFocus (hwnd);

    if (attached)
        AttachThreadInput (foregroundThread, ourThread, FALSE);
   #else
    (void) nativeWindowHandle;
   #endif
}
}
