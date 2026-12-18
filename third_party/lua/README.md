Lua 5.2.4, the src/ folder of the official release (lua-5.2.4.tar.gz from https://www.lua.org/ftp/, SHA-256
b9e2e4aad6789b3b63a056d442f7b39f0ecfca3ae0f1fc0ae4e9614401b69f4b), without the stand-alone lua.c and luac.c. MIT license:
COPYRIGHT.

Used by the unit tests only (tests/unit/test_lua_syntax.cpp): every Lua chunk the DLL hands to the game is compiled
with the same Lua version the game runs (Infinity Engine EE: Lua 5.2), so a syntax error fails the build. Not part of
pst_forever.dll.
