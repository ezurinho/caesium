# Releasing

1. Update `project(caesium VERSION x.y.z)` in `CMakeLists.txt`, the README download
   badge and install lines, and the top of `docs/RELEASE_NOTES.md`.
2. Build and test:

```bat
cmake -S . -B build -DCAESIUM_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

3. Create the tag and release as the owner (the workflow token is not allowed to create releases):

```bat
git tag vx.y.z
git push origin vx.y.z
gh release create vx.y.z --title "CAESIUM x.y.z" --notes-file docs/RELEASE_NOTES.md
```

4. Let `.github/workflows/release.yml` build and upload `caesium.exe`, `caesium-core.dll`, `caesium-sandbox.exe`, `caesium-signatures.json`, `caesium-<version>-setup.exe` (built by `scripts/make-installer.ps1`), `caesium-<version>.zip` and `SHA256SUMS.txt` to the existing release. The workflow fails when the release is missing rather than creating one.
5. Verify:

```bat
gh release view vx.y.z --json assets --jq '.assets[].name'
```

The app checks `https://api.github.com/repos/ezurinho/caesium/releases/latest`; a release without `caesium.exe`, `caesium-core.dll` and `SHA256SUMS.txt` shows a clear error in the Updates window instead of a download button. Run `python3 scripts/verify-update.py --self-test` for the offline check of the update contract.
