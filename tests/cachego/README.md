# CacheRDD direct Go compatibility check

This standalone experiment checks whether a Caché or IRIS server accepts two
read-only calls on one authenticated connection. It has no dependency on
cbind, Java, ODBC, or a gateway. It does not change the Harbour driver. Use a disposable preconfigured test namespace with Vouch.XhbRdd
installed. No table creation, updates, package mapping, or schema setup is
performed.

## Running

Set AF_CACHE_ADDR to host:port and AF_TEST_NAMESPACE to the test namespace.
Provide AF_TEST_USER and AF_TEST_PASSWORD via the test process environment
using a dedicated test account. Do not put secrets in command arguments.
Use printable ASCII login parameters for this initial experiment. The
default connection requires TLS and system trust for the endpoint host.
For a loopback-only test or authenticated local tunnel to a non-TLS test
listener, set AF_CACHE_LOCAL_PLAIN=YES and use a numeric loopback address.

From this directory, use Go 1.23 or later. Run `go test ./...` and
`go build .`. On macOS and Linux run `./cachego` with the environment
above. On Windows, the following PowerShell example prompts for the
test credentials and clears them after the run.

```powershell
$env:AF_CACHE_ADDR = Read-Host 'TLS host:port'
$env:AF_TEST_NAMESPACE = Read-Host 'Test namespace'
$account = Get-Credential -Message 'Dedicated test account'
if ($null -eq $account) { throw 'Cancelled' }
try {
    $env:AF_TEST_USER = $account.UserName
    $env:AF_TEST_PASSWORD = $account.GetNetworkCredential().Password
    .\cachego.exe
} finally {
    Remove-Item Env:AF_TEST_PASSWORD, Env:AF_TEST_USER -ErrorAction SilentlyContinue
    Remove-Variable account
}
```

When reporting results, include the server version, client OS and
success or failing stage. Redact hostnames, IP addresses, namespaces and
credentials. Do not paste raw connection errors into public issues.

Success requires a numeric 1 from RddJustATrip(1) and a valid YYYYMMDD
date from RddDateTime(1). On failure the program exits with a nonzero
status and reports the failing stage where available. There are no retries.
One failure alone cannot distinguish a protocol mismatch from server
configuration, permissions, or class deployment problems.

## Evidence and limits

The message layout targets the IRIS protocol used by
[go-irisnative](https://github.com/caretdev/go-irisnative/tree/97ff78dcce8a0a3fcb8cf7a677bc1d8b3504e3e2).
The class request fixture came from that driver's Message.Dump(2).
Run `go test -race ./...` to exercise the simulated server. Live compatibility
with older Caché, including its handshake, login fields, class dispatch and
response encoding, is unverified. Do not use this probe for production data.

CacheRDD's cache.c names 39 RDD methods. The supplied server/Vouch.XhbRdd.cls
declares 38 of those names. RddOrdGoto appears in the C CacheGoto wrapper
but has no matching declaration in that class. Confirm the deployed class
version before assuming the operation is available. The count excludes
client-side SQL, metadata, and transaction APIs.

Before integration, verify binary fields and character encoding, persistent
work area and lock ownership, ordered navigation and same-session transaction
semantics. Fail closed on any unsupported operation. A successful date
request alone cannot establish any of these capabilities.
