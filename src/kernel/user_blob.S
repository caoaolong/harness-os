/* Ring-3 shell image, built from src/user/shell.c and linked at
   USER_IMAGE_BASE. user.c copies these bytes into user pages. */
.section .rodata
.global user_blob_start
.global user_blob_end
user_blob_start:
.incbin "build/user/shell.bin"
user_blob_end:
