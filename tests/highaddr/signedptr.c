/* Control for highaddr.exe: a 32-bit LAA program with the classic LAA bug (a pointer read as a signed int).
 * Run alone it passes (exit 0): Windows gives it low addresses.  Run under highaddr.exe it must fail (exit 3).
 * If it passes under highaddr too, the launcher did not push the allocations high and a clean game run proves nothing.
 *   cl /nologo /O2 signedptr.c /link /LARGEADDRESSAWARE        (from a "x86 Native Tools" prompt)
 */
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    char *heap = (char *)malloc(1 << 20);
    int asInt = (int)(size_t)heap;
    printf("malloc returned %p (as int %d)\n", (void *)heap, asInt);
    if (asInt < 0) {
        printf("FAIL: the pointer is negative as an int -- code that compares it as signed breaks here\n");
        return 3;
    }
    printf("ok: below 2 GB\n");
    free(heap);
    return 0;
}
