# CacheRDD read-only C++17 test

Review CacheRDD.cpp before compiling. This source package includes no executable,
build script, Go runtime, or vendor DLL. It tests whether the existing server
accepts the IRIS-style handshake and two fixed Vouch.XhbRdd class calls.
Use an isolated test namespace and a dedicated low-privilege test account.

## Windows with Visual Studio

In an x64 Native Tools Command Prompt, change to the extracted source folder.

```bat
cl /EHsc /std:c++17 /W4 CacheRDD.cpp ws2_32.lib
CacheRDD.exe
```

The default build connects only to 127.0.0.1. Run it on a test machine
with a local Caché listener or use an administrator-approved authenticated
tunnel to the test server. Enter the local listening port (Enter accepts
1972), test namespace, user and password. The password prompt hides input.
Use an interactive console. The probe accepts printable ASCII fields of
1 to 253 characters. The login encoding is reversible. Trust the local
listener before supplying credentials.

## Direct remote connections with TLS

If the test endpoint supports TLS, compile with CACHE_TLS and an installed
OpenSSL 3 development kit. For example, from the same Visual Studio prompt,
set OPENSSL_ROOT to your kit directory and adjust the library paths as needed.

```bat
cl /EHsc /std:c++17 /W4 /DCACHE_TLS /I"%OPENSSL_ROOT%\include" CacheRDD.cpp /link /LIBPATH:"%OPENSSL_ROOT%\lib" libssl.lib libcrypto.lib ws2_32.lib
CacheRDD.exe
```

Use a DNS name covered by the server certificate. OpenSSL must trust its
issuer. Set SSL_CERT_FILE to an approved CA bundle if needed. This build
requires verified TLS and never retries in plaintext.

For macOS or Linux use `c++ -std=c++17 CacheRDD.cpp -o cache-test`.
For TLS add `-DCACHE_TLS` and the include and link flags from
`pkg-config --cflags --libs openssl`.

## What to report

Share only the PASS or FAIL line, Caché version and OS. Keep connection
details and credentials private. The program makes one login attempt, calls
RddJustATrip(1) and RddDateTime(1) on the same session, then disconnects.
It expects 1 and a valid YYYYMMDD date. It opens no tables and issues no
writes. A login can still appear in server audit logs.

This is an experimental connectivity check. Live Caché interoperability,
transaction behavior and record locking remain unverified. Both local and
TLS builds were tested on macOS with simulated replies. The local Windows
x64 version was cross-compiled only.
