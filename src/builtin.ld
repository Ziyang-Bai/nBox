/* Keep the upstream BuiltinFileBlob descriptors in RAM and put their payloads
   at the end of the .tns, outside the image loaded by Ndless. */
SECTIONS {
    .builtin (INFO) : {
        __nbox_files_start = .;
        *(.rodata._ZL*bin_*)
        *(.data.JPNZN16X .data.SHMZN14X)
        __nbox_files_end = .;
    }
}
