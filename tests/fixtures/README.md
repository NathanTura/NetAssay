# Test fixtures

`env_check_recorded.json` is the **real output** of `backend/system/env_check.sh`, recorded on the development machine on 2026-12-15 (Ubuntu 26.04.1 LTS on WSL 2, NAT networking, TShark not installed). The parser tests use it so they test genuine data without needing WSL.

The other `*_recorded.*` files are real outputs of the matching scripts in `backend/network`, `backend/diagnostics`, `backend/monitoring`, `backend/connections` and `backend/speedtest`, recorded the same day. `sockets_recorded.json` was taken while a `python3` listener on port 18080 was open, so it contains one socket with a visible process.

They are test input only and are never shown in the application. To re-record it, run this in PowerShell:

```powershell
wsl -d Ubuntu --exec bash -c 'bash /mnt/c/Users/user/Desktop/NetmanQT/backend/system/env_check.sh > /mnt/c/Users/user/Desktop/NetmanQT/tests/fixtures/env_check_recorded.json'
```
