/*
    Scan Tailor - Interactive post-processing tool for scanned pages.

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef OPENMP_WAIT_POLICY_H_
#define OPENMP_WAIT_POLICY_H_

#if defined(__linux__) && defined(_OPENMP)
#include <stdlib.h>
#include <sys/auxv.h>
#include <unistd.h>
#endif

namespace openmp_wait_policy
{

// Threads that spin make the many short parallel loops of imageproc up to 4 times slower when other programs use the CPU.
inline void usePassiveWait(char** argv)
{
#if defined(__linux__) && defined(_OPENMP)
    if (getenv("OMP_WAIT_POLICY") != nullptr || getenv("GOMP_SPINCOUNT") != nullptr) {
        return;
    }

    // Without a program interpreter, /proc/self/exe can be ld.so that started this program, so a new start is not safe.
    if (getauxval(AT_BASE) == 0) {
        return;
    }

    // libgomp reads OMP_WAIT_POLICY only when it loads, so the process starts again with the new value.
    setenv("OMP_WAIT_POLICY", "PASSIVE", 1);
    execv("/proc/self/exe", argv);

    // The process continues with the active policy, so the environment must not tell a different value.
    unsetenv("OMP_WAIT_POLICY");
#else
    (void)argv;
#endif
}

}

#endif
