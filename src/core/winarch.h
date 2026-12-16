#pragma once
// 32-bit and 64-bit Windows: the builder and the apps it exports can be 32-bit or 64-bit programs.
// A 32-bit program runs on both; a 64-bit one does not start on 32-bit Windows. The helper programs
// the app starts (the AI engine llama-server, a portable Python) are checked before they are used,
// so on 32-bit Windows the app falls back cleanly (built-in designer, Python from PATH) instead
// of failing to start them.
#include <QString>

namespace WinArch {

enum Machine { Unknown = 0, X86 = 0x014c, X64 = 0x8664, Arm64 = 0xAA64, Arm = 0x01c4 };

// The CPU type a Windows program (.exe/.dll) was built for, read from its PE header; Unknown for
// anything else (not a file, ELF/Mach-O programs, scripts).
Machine programMachine(const QString &path);

// The CPU architecture of the operating system ("i386", "x86_64", "arm64", ...), not of this
// process: a 32-bit builder on 64-bit Windows reports "x86_64". SGAB_FAKE_OS_ARCH overrides it
// (tests: simulate 32-bit Windows on a 64-bit PC).
QString osArchitecture();
bool osIs64Bit();

// True if this PC can start the program. Programs that are not Windows programs, or whose type
// cannot be read, count as runnable (the normal start-up error handling covers them).
bool canRun(const QString &path);

// "32-bit" or "64-bit": this program itself.
QString thisProgramBits();

}
