/* Ring-3 demo image, built from src/user/hello.S and linked at
   USER_IMAGE_BASE. user.c copies these bytes into a user page. */
.section .rodata
.global user_blob_start
.global user_blob_end
user_blob_start:
.incbin "build/user/hello.bin"
user_blob_end:
