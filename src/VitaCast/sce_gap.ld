/* One spare page between the code and the data. vita-elf-create puts the
 * module's import and export tables (about 2 KB here) at the end of the
 * code segment; when the code happened to end less than that before the
 * next page, it failed with "segment 1 overlaps" (2026-12-07). Added to the
 * default linker script, not in place of it. */
SECTIONS
{
  . = . + 0x1000;
}
INSERT BEFORE .init_array;
