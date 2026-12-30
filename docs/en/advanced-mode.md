# Advanced mode

[Русский](../../COMPATIBILITY.md)

Advanced mode opens the full Throne interface. Choose **Выход** (Exit) from the GrandpaVpn tray menu, then run this from the program folder:

```powershell
./GrandpaVpn.exe --advanced
```

To return to simple mode, exit the app and open GrandpaVpn normally. Only one mode can run at a time with the same data. If the other mode is open, GrandpaVpn asks you to exit it first.

## Feature comparison

| Feature | Advanced mode | Simple mode |
|---|---|---|
| Subscriptions | Multiple groups, settings and schedules | One subscription, automatic and manual updates |
| Server selection | Manual or automatic | Automatic |
| Profiles and chains | Editors available | Hidden |
| Routing | Custom rules | Bypass Russia preset |
| DNS | Editable | Saved settings are applied |
| Extra cores | Configurable | Not configurable |
| Tests | Manual tests available | Automatic latency and speed checks |
| Traffic statistics | History and charts | Collected but not shown |
| Diagnostics | Log and rule tester | Status messages |
| Backups | Export and restore, including WebDAV | Hidden |

The package does not include external cores that need a separate executable. Updates from Throne releases are disabled. Install new GrandpaVpn versions from the settings in simple mode.

## Shared data

Both modes use the same database for profiles, groups, statistics and test results.

- Simple mode starts with the VPN off unless Windows starts it at sign-in. **Turn VPN on with Windows** in simple mode and **Start with system** in advanced mode control the same scheduled task. That task always opens simple mode and turns the VPN on.
- The simple mode language, Russian by default, and its light or dark theme are separate from those in advanced mode. When connecting, simple mode enables TUN and uses the **GrandpaVpn · Bypass Russia** group route.
- Simple mode applies the saved TUN device, DNS and kill switch settings. It disables additional JSON inbounds, API dashboards and the second WARP exit for the session.
- Simple mode does not overwrite the global settings saved in advanced mode.
- If you edit the route or auto selector created by GrandpaVpn, your changes are kept and simple mode creates a separate entry for itself.
- If no subscription is selected, simple mode uses the only active, non-empty subscription. If there are several, it asks for a link and adds it as a new group.
- Simple mode updates only its selected subscription. It does not import routes from the provider or update remote routes and IP lists.

`config/grandpa.ini` stores the language and theme of simple mode and the IDs of the entries it uses. Restoring a backup resets the affected IDs, so new service entries may appear afterward.

## Links and files

GrandpaVpn uses the `grandpavpn://` URL scheme. Associated links and files open in advanced mode.
