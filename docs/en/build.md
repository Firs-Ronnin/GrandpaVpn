# Build and release

[Русский](../../BUILD.md)

GrandpaVpn targets Windows x64. The [GitHub Actions workflow](../../.github/workflows/windows.yml) builds, tests and packages the app.

## Build with GitHub Actions

1. Open **Actions → GrandpaVpn Windows x64 → Run workflow** and select a branch.
2. To build a specific version, enter an existing tag such as `1.0.1` or `v1.0.1` in **Optional release tag**. Otherwise, leave it empty.
3. Leave **Optional run ID** empty and start the workflow.
4. When it finishes, download the installer or ZIP from **Artifacts**.

A manual build does not change GitHub Releases, even when a tag is given.

| Option | Purpose |
|---|---|
| **Optional release tag** | Build the commit of an existing version tag |
| **Reuse compiled C and C++ objects with sccache** | Use the compiler cache. On by default |
| **Warm Qt cache only** | Build and test the Qt client without packaging it |
| **Optional run ID** | Add files from an earlier tag build to a release |

### Versioning

The version comes from a Git tag in the form `X.Y.Z` or `vX.Y.Z`. Without a tag on the commit, the workflow uses the highest version in the branch history and adds `-dev.<8-character commit hash>`. If a commit has several version tags, specify one explicitly.

## Build steps

The workflow file is the reference for exact tool versions and commands. It runs on `windows-2022` and uses:

- MSVC x64, CMake and Ninja
- Go, `protoc`, `protoc-gen-go` and `protoc-gen-go-grpc`
- Qt 6 and OpenSSL builds from the Throne project
- Inno Setup, downloaded by the packaging script

| Step | Script |
|---|---|
| Generate protobuf code, test and build the Go core | [`script/build_go.sh`](../../script/build_go.sh) |
| Assemble the package and check routing rules | [`script/deploy_windows.sh`](../../script/deploy_windows.sh) |
| Check the assembled package | [`script/check_windows.ps1`](../../script/check_windows.ps1) |
| Create the ZIP, installer and checksums | [`script/pack_release.sh`](../../script/pack_release.sh) |

The Qt client is built with CMake between the first two steps. The shell scripts require Git Bash.

Some dependencies are downloaded from moving branches or "latest" links, so builds are not fully reproducible.

## Tests

CMake adds the client tests when `GRANDPAVPN_TESTS` is enabled. After building with this option, run:

```powershell
ctest --test-dir build -R '^simple_' --no-tests=error --output-on-failure
```

To check an unpacked build, run this from the repository root:

```powershell
./script/check_windows.ps1 -Package 'C:\Apps\GrandpaVpn'
```

This checks the package files, Russian translation, TLS support and core response. It does not turn on the VPN or test real routing.

[`script/test_installer.ps1`](../../script/test_installer.ps1) installs and removes the app. It is intended only for the disposable GitHub Actions machine.

The manual [release checklist](../../TESTING.md) is in Russian.

## Publish a release

1. Tag the release commit and push the tag, replacing `X.Y.Z` with the new version:

   ```powershell
   git tag X.Y.Z
   ```

   ```powershell
   git push origin refs/tags/X.Y.Z
   ```

2. Wait for the build and the **Attach release files** job to finish.
3. If the release did not exist, the workflow creates a draft. Test the files, then select **Publish release**.

If the release already exists, the workflow adds only missing files and keeps its description and status. Files added to a published release become public immediately.

Installed clients offer the latest published release. Drafts and pre-releases are ignored. The client relies on the names of the installer and the `SHA256SUMS.txt` file, so do not rename them.

### Attach missing files without rebuilding

Run the workflow from `main` with the exact tag in **Optional release tag** and the ID of that tag's successful build in **Optional run ID**. The ID is the number after `/actions/runs/` in the run's URL. The original artifacts must not have expired.

The job stops if existing release files do not match the build. It never deletes or replaces files.

## Distribution

When distributing binaries, follow [GPLv3](../../LICENSE) and provide the corresponding source code. The source artifact does not contain every external dependency, so check it against the actual build. Also check the license terms for Qt, OpenSSL, Go modules, the dashboard and rule sets.

## Update the Throne base

GrandpaVpn is based on [Throne commit `56cc656`](https://github.com/throneproj/Throne/tree/56cc656a7d266d08d3807c53d982fd0a4b327f49). Port upstream changes in a separate branch. Check executable names, elevation, the data directory, link handlers and language settings, then repeat the build and package checks.
