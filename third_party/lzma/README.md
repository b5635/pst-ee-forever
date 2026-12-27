LZMA SDK 23.01 (Igor Pavlov, https://www.7-zip.org/sdk.html), the 7z decoder only. Used by
`src/config_tool/linux/unpack_7z.cpp`: the options window of the native Linux game unpacks the `.7z` release with it,
so the updater needs no 7-Zip program on the player's computer.

The files are copied unchanged from the `C` folder of the 7-Zip 23.01 source (Debian's `7zip_23.01+dfsg.orig.tar.xz`,
SHA-256 `6978363c749f4d83b256912eb4138e6447b74b37af24ec74146097607581bb88`). Left out: everything that compresses,
PPMd (the release is packed with LZMA2 only), AES and the 7z SFX/installer code. Nothing is changed by hand.

Every file says at its top that it is public domain; `LICENSE` repeats it.
