# Changelog

## [6.0.0](https://github.com/opencloud-eu/desktop/releases/tag/v6.0.0) - 2026-12-26

### ❤️ Thanks to all contributors! ❤️

@Bardan2, @Scafir, @TheOneRing, @fracturehill, @prashant-gurung899, @saw-jan, @shribisha613, @treee111

### 💥 Breaking changes

- ci: use the 6.0 craft cache with Qt 6.12.1 [[#1341](https://github.com/opencloud-eu/desktop/pull/1341)]

### 📈 Enhancement

- feat(macos): serve the socket API from the app group [[#1351](https://github.com/opencloud-eu/desktop/pull/1351)]

### 🐛 Bug Fixes

- fix: match the app provider by file extension only [[#1342](https://github.com/opencloud-eu/desktop/pull/1342)]
- fix: fully qualify invokable argument types for moc [[#1349](https://github.com/opencloud-eu/desktop/pull/1349)]
- fix: fully qualify slot argument types for moc [[#1348](https://github.com/opencloud-eu/desktop/pull/1348)]
- fix: fully qualify signal argument types for moc [[#1344](https://github.com/opencloud-eu/desktop/pull/1344)]
- fix: keep the known file id when uploading an existing file [[#1339](https://github.com/opencloud-eu/desktop/pull/1339)]
- Check ENDSESSION_LOGOFF as a flag in the WM_ENDSESSION handler [[#1331](https://github.com/opencloud-eu/desktop/pull/1331)]
- Use the AppImage integration desktop file name for notifications and app id [[#1330](https://github.com/opencloud-eu/desktop/pull/1330)]
- CmdOptions: Always load the system excludes [[#1301](https://github.com/opencloud-eu/desktop/pull/1301)]
- CmdOptions: Use correct user input for upload limit [[#1299](https://github.com/opencloud-eu/desktop/pull/1299)]

## [5.0.0](https://github.com/opencloud-eu/desktop/releases/tag/v5.0.0) - 2026-12-02

### ❤️ Thanks to all contributors! ❤️

@Asmitapaudel, @Bardan2, @Mortimer-RR, @TheOneRing, @dragotin, @flimmy, @fracturehill, @jnodev, @jnweiger, @junkerderprovinz, @prashant-gurung899, @saw-jan, @treee111, @v-scharf

### 💥 Breaking changes

- Remove .OpenCloudSync.log we have the sync log in the ui and extensiv… [[#1132](https://github.com/opencloud-eu/desktop/pull/1132)]

### ✨ Features

- Register the sync root in the GTK and KDE sidebars and install the ap… [[#1252](https://github.com/opencloud-eu/desktop/pull/1252)]
- oauth: don't invalidate refresh token if server is unavailable [[#1244](https://github.com/opencloud-eu/desktop/pull/1244)]
- add support for arm platforms [[#1210](https://github.com/opencloud-eu/desktop/pull/1210)]
- Reimplement the windows context menu [[#1190](https://github.com/opencloud-eu/desktop/pull/1190)]
- Json theme [[#1114](https://github.com/opencloud-eu/desktop/pull/1114)]
- Extend context menu with copy to clipboard [[#1115](https://github.com/opencloud-eu/desktop/pull/1115)]

### 🐛 Bug Fixes

- Don't assert on a parent that is not a placeholder yet [[#1316](https://github.com/opencloud-eu/desktop/pull/1316)]
- oauth: fix WebFinger subject check for internationalized domain names [[#1281](https://github.com/opencloud-eu/desktop/pull/1281)]
- Fix folder stuck in Queued state after a spurious file change [[#1287](https://github.com/opencloud-eu/desktop/pull/1287)]
- Work around broken mac os palette [[#1282](https://github.com/opencloud-eu/desktop/pull/1282)]
- Don't show .vault folders in the selective sync widget [[#1264](https://github.com/opencloud-eu/desktop/pull/1264)]
- Fix selective syncing of previously unsynced folders [[#1270](https://github.com/opencloud-eu/desktop/pull/1270)]
- Load web URL for newly added spaces [[#1267](https://github.com/opencloud-eu/desktop/pull/1267)]
- Don't drop changes that failed with Message [[#1250](https://github.com/opencloud-eu/desktop/pull/1250)]
- Return std::optional from Utility::stringToEnum [[#1249](https://github.com/opencloud-eu/desktop/pull/1249)]
- Re-enable share status indicator in shell extension overlay [[#1236](https://github.com/opencloud-eu/desktop/pull/1236)]
- Don't leak properties from non-200 propstat into the next response [[#1251](https://github.com/opencloud-eu/desktop/pull/1251)]
- Fix mem leak in JobQueue [[#1243](https://github.com/opencloud-eu/desktop/pull/1243)]
- Discovery: Don't treat replaced virtual files as placeholders [[#1232](https://github.com/opencloud-eu/desktop/pull/1232)]
- Fix WITH_HTTP2=OFF, the value was not applied [[#1222](https://github.com/opencloud-eu/desktop/pull/1222)]
- Ci: import qt backport for fontconfig crash [[#1189](https://github.com/opencloud-eu/desktop/pull/1189)]
- Mirror layout for RTL languages [[#1180](https://github.com/opencloud-eu/desktop/pull/1180)]
- Fix broken scrollbar in SpacesView [[#1186](https://github.com/opencloud-eu/desktop/pull/1186)]
- Fix incorrect parsing of translation strings [[#1168](https://github.com/opencloud-eu/desktop/pull/1168)]
- Filter out vault spaces which are not yet supported [[#1170](https://github.com/opencloud-eu/desktop/pull/1170)]
- Fix hanging sync if propfind after upload fails [[#1169](https://github.com/opencloud-eu/desktop/pull/1169)]
- Recover TUS uploads whose resume URL is no longer valid [[#1145](https://github.com/opencloud-eu/desktop/pull/1145)]
- Fix sorting by file size in IssuesWidget [[#1160](https://github.com/opencloud-eu/desktop/pull/1160)]
- Ensure the default sync root is always saved [[#1134](https://github.com/opencloud-eu/desktop/pull/1134)]
- CI: mac: backport https://qt-project.atlassian.net/browse/QTBUG-150017 [[#1143](https://github.com/opencloud-eu/desktop/pull/1143)]
- Invalidate the discovery state when hidden files are enabled [[#1029](https://github.com/opencloud-eu/desktop/pull/1029)]
- Fix some leaks in the linux folder watcher [[#1120](https://github.com/opencloud-eu/desktop/pull/1120)]
- Cfapi: Fix attributes of newly created folder [[#1135](https://github.com/opencloud-eu/desktop/pull/1135)]
- Don't sync .vault folders for now [[#1118](https://github.com/opencloud-eu/desktop/pull/1118)]
- Close all handles of FolderWatcher [[#1107](https://github.com/opencloud-eu/desktop/pull/1107)]
- Backport fix for systray crash in macOS 27 [[#1109](https://github.com/opencloud-eu/desktop/pull/1109)]
- Cfapi::updatePlaceholderState only update meta data if file is virtual [[#1103](https://github.com/opencloud-eu/desktop/pull/1103)]
- Fix endless loop in wizard on failed auth [[#1090](https://github.com/opencloud-eu/desktop/pull/1090)]
- Display logout button if reauthentication failed [[#1089](https://github.com/opencloud-eu/desktop/pull/1089)]
- Fix check for OAuth::PromptValuesSupported [[#1091](https://github.com/opencloud-eu/desktop/pull/1091)]

### 📈 Enhancement

- make cfapi registration more resilient [[#1213](https://github.com/opencloud-eu/desktop/pull/1213)]
- Remove mac os opt out from liquid glass [[#1171](https://github.com/opencloud-eu/desktop/pull/1171)]
- Improve keyboard navigation in context menus [[#1155](https://github.com/opencloud-eu/desktop/pull/1155)]
- Reduce number of possible stats in LocalInfo [[#1123](https://github.com/opencloud-eu/desktop/pull/1123)]
- Cfapi: Reuse created handles [[#1104](https://github.com/opencloud-eu/desktop/pull/1104)]
- Update system info string format in theme.cpp [[#1076](https://github.com/opencloud-eu/desktop/pull/1076)]
- Fallback to consent if prompt_values_supported is not exposed [[#1092](https://github.com/opencloud-eu/desktop/pull/1092)]
- cleanup and make errors translatable [[#1083](https://github.com/opencloud-eu/desktop/pull/1083)]

### 📦️ Dependencies

- Update craft dependencies [[#1265](https://github.com/opencloud-eu/desktop/pull/1265)]
- Ci: use our own cache [[#1207](https://github.com/opencloud-eu/desktop/pull/1207)]
- build(deps): bump signpath/github-action-submit-signing-request from 2 to 3 [[#1100](https://github.com/opencloud-eu/desktop/pull/1100)]

## [4.0.0](https://github.com/opencloud-eu/desktop/releases/tag/v4.0.0) - 2026-09-03

### ❤️ Thanks to all contributors! ❤️

@Asmitapaudel, @NeoTheFox, @TheOneRing, @anon-pradip, @bernardgut, @db-ot, @dragotin, @flimmy, @guruz, @individual-it, @kaivol, @p-fruck, @paolostivanin, @prashant-gurung899, @saw-jan, @tbsbdr, @willyp713

### 💥 Breaking changes

- Update Qt to 6.11, this removes support for MacOS 12 [[#762](https://github.com/opencloud-eu/desktop/pull/762)]

### ✨ Features

- Use webfinger for OIDC parameter discovery [[#847](https://github.com/opencloud-eu/desktop/pull/847)]

### 🐛 Bug Fixes

- Abort a hydration request on failure [[#1067](https://github.com/opencloud-eu/desktop/pull/1067)]
- Remove special handling of 404 during oauth refresh [[#1046](https://github.com/opencloud-eu/desktop/pull/1046)]
- Extend ignore file with .Trash to follow https://specifications.freed… [[#1038](https://github.com/opencloud-eu/desktop/pull/1038)]
- Fix issue with unicode paths in qml [[#1027](https://github.com/opencloud-eu/desktop/pull/1027)]
- Fix fallback to wrong icon font [[#1018](https://github.com/opencloud-eu/desktop/pull/1018)]
- Disable HTTP/2 support again [[#1010](https://github.com/opencloud-eu/desktop/pull/1010)]
- fix(libsync): treat transient network errors as per-file retries, not whole-run aborts [[#970](https://github.com/opencloud-eu/desktop/pull/970)]
- fix(libsync): resume a TUS upload from the server's offset on a 409 mismatch [[#971](https://github.com/opencloud-eu/desktop/pull/971)]
- fix: decode JWT segments as Base64url (RFC 7515) [[#978](https://github.com/opencloud-eu/desktop/pull/978)]
- Fix account stuck in "Connecting" state after network switch [[#969](https://github.com/opencloud-eu/desktop/pull/969)]
- fix(creds): keep the job queue alive across transient token refreshes [[#955](https://github.com/opencloud-eu/desktop/pull/955)]
- FetchServerSettingsJob always emit finished [[#824](https://github.com/opencloud-eu/desktop/pull/824)]
- Fix path passed to pinstate [[#810](https://github.com/opencloud-eu/desktop/pull/810)]
- Fix canonicalPath for drives (c:) [[#701](https://github.com/opencloud-eu/desktop/pull/701)]

### 📈 Enhancement

- Windows: Shorten name of explorer entry [[#1068](https://github.com/opencloud-eu/desktop/pull/1068)]
- Refactor plugin loading [[#839](https://github.com/opencloud-eu/desktop/pull/839)]
- Update SVG logo with new design [[#711](https://github.com/opencloud-eu/desktop/pull/711)]

### 📦️ Dependencies

- build(deps): bump actions/stale from 10 to 11 [[#1003](https://github.com/opencloud-eu/desktop/pull/1003)]
- build(deps): bump actions/cache from 5 to 6 [[#958](https://github.com/opencloud-eu/desktop/pull/958)]
- build(deps): bump actions/checkout from 6 to 7 [[#956](https://github.com/opencloud-eu/desktop/pull/956)]
- Bump actions/upload-artifact from 6 to 7 [[#831](https://github.com/opencloud-eu/desktop/pull/831)]
- Bump actions/cache from 4 to 5 [[#758](https://github.com/opencloud-eu/desktop/pull/758)]
- Bump actions/upload-artifact from 5 to 6 [[#757](https://github.com/opencloud-eu/desktop/pull/757)]

## [3.0.3](https://github.com/opencloud-eu/desktop/releases/tag/v3.0.3) - 2025-12-08

### ❤️ Thanks to all contributors! ❤️

@TheOneRing, @anon-pradip, @individual-it

## [3.0.2](https://github.com/opencloud-eu/desktop/releases/tag/v3.0.2) - 2025-11-27

### ❤️ Thanks to all contributors! ❤️

@individual-it

## [3.0.0](https://github.com/opencloud-eu/desktop/releases/tag/v3.0.0) - 2025-11-25

### ❤️ Thanks to all contributors! ❤️

@Copilot, @K900, @Svanvith, @TheOneRing, @anon-pradip, @fschade, @individual-it, @jnweiger, @kulmann, @prashant-gurung899, @saw-jan

### 💥 Breaking changes

- Remove unused code from UploadInfo [[#637](https://github.com/opencloud-eu/desktop/pull/637)]
- Implement a beta channel branding [[#489](https://github.com/opencloud-eu/desktop/pull/489)]
- Use utf16 for the rotating log, to reduce string conversions [[#467](https://github.com/opencloud-eu/desktop/pull/467)]
- Remove unused fields in sqlite table [[#419](https://github.com/opencloud-eu/desktop/pull/419)]
- Add Windows VFS [[#305](https://github.com/opencloud-eu/desktop/pull/305)]
- Enable http2 support by default [[#333](https://github.com/opencloud-eu/desktop/pull/333)]

### 🐛 Bug Fixes

- Terminate sync before an account is removed [[#699](https://github.com/opencloud-eu/desktop/pull/699)]
- Abort if tus did not receive a location header and the upload is not … [[#693](https://github.com/opencloud-eu/desktop/pull/693)]
- Ensure that a retry happens after the minimal ignorelist timeout [[#664](https://github.com/opencloud-eu/desktop/pull/664)]
- Eit error if .well-known was not found [[#663](https://github.com/opencloud-eu/desktop/pull/663)]
- Fix enqueing of paused folders [[#662](https://github.com/opencloud-eu/desktop/pull/662)]
- Pause sync before we terminate [[#642](https://github.com/opencloud-eu/desktop/pull/642)]
- Make sync scheduling more predictable [[#641](https://github.com/opencloud-eu/desktop/pull/641)]
- Don't persist invalid upload info [[#638](https://github.com/opencloud-eu/desktop/pull/638)]
- Fix quota not display until folder synced [[#622](https://github.com/opencloud-eu/desktop/pull/622)]
- Don't use mtime -1  [[#616](https://github.com/opencloud-eu/desktop/pull/616)]
- Properly abort sync on error [[#611](https://github.com/opencloud-eu/desktop/pull/611)]
- Fix plugin loading with ecm 6.19 [[#608](https://github.com/opencloud-eu/desktop/pull/608)]
- Modify APPLICATION_REV_DOMAIN in beta builds to make coinstallable [[#587](https://github.com/opencloud-eu/desktop/pull/587)]
- Only count enabled spaces when computing the number of spaces to sync [[#571](https://github.com/opencloud-eu/desktop/pull/571)]
- Abort sync if connection is lost [[#562](https://github.com/opencloud-eu/desktop/pull/562)]
- Fix: Attempted sync on non syncable Folder [[#533](https://github.com/opencloud-eu/desktop/pull/533)]
- Don't mark restorations as excluded [[#498](https://github.com/opencloud-eu/desktop/pull/498)]
- Sync Scheduler: Ensure the current sync is actually running [[#452](https://github.com/opencloud-eu/desktop/pull/452)]
- Fix leak of accountstates [[#445](https://github.com/opencloud-eu/desktop/pull/445)]
- Fix color for selected space [[#437](https://github.com/opencloud-eu/desktop/pull/437)]
- Don't truncate inode on Windows [[#412](https://github.com/opencloud-eu/desktop/pull/412)]
- Fix printing of duration [[#400](https://github.com/opencloud-eu/desktop/pull/400)]
- Don't try LockFile on directories [[#366](https://github.com/opencloud-eu/desktop/pull/366)]
- OAuth: Only display user name in an error if we have one [[#355](https://github.com/opencloud-eu/desktop/pull/355)]

### 📈 Enhancement

- Ensure the version is included in the crash log [[#691](https://github.com/opencloud-eu/desktop/pull/691)]
- change help URL to the right docs URL [[#466](https://github.com/opencloud-eu/desktop/pull/466)]
- Folder watcher: ignore changes in short lived files [[#455](https://github.com/opencloud-eu/desktop/pull/455)]
- Fix assert in httplogger if a cached request is actuall send [[#456](https://github.com/opencloud-eu/desktop/pull/456)]
- Sync description and space name to Windows [[#443](https://github.com/opencloud-eu/desktop/pull/443)]
- Replace csync C code with std::filesystem [[#393](https://github.com/opencloud-eu/desktop/pull/393)]
- Remove margins around the content widgets [[#377](https://github.com/opencloud-eu/desktop/pull/377)]

### 📦️ Dependencies

- Bump actions/checkout from 5 to 6 [[#709](https://github.com/opencloud-eu/desktop/pull/709)]
- Bump actions/upload-artifact from 4 to 5 [[#620](https://github.com/opencloud-eu/desktop/pull/620)]
- Bump actions/checkout from 4 to 5 [[#502](https://github.com/opencloud-eu/desktop/pull/502)]
- Bump actions/stale from 9 to 10 [[#520](https://github.com/opencloud-eu/desktop/pull/520)]

## [2.0.0](https://github.com/opencloud-eu/desktop/releases/tag/v2.0.0) - 2025-07-03

### ❤️ Thanks to all contributors! ❤️

@TheOneRing, @anon-pradip, @individual-it, @michaelstingl, @prashant-gurung899

### 💥 Breaking changes

- Enable http2 support by default [[#333](https://github.com/opencloud-eu/desktop/pull/333)]
- Since Qt 6.8 network headers are normalized to lowercase [[#308](https://github.com/opencloud-eu/desktop/pull/308)]
- Remove Theme::linkSharing and Theme::userGroupSharing [[#279](https://github.com/opencloud-eu/desktop/pull/279)]
- Remove unsupported solid avatar color branding [[#280](https://github.com/opencloud-eu/desktop/pull/280)]
- Remove Theme::wizardUrlPostfix [[#278](https://github.com/opencloud-eu/desktop/pull/278)]
- Read preconfigured server urls [[#275](https://github.com/opencloud-eu/desktop/pull/275)]
- Require global settings to always be located in /etc/ [[#268](https://github.com/opencloud-eu/desktop/pull/268)]
- Move default exclude file to a resource [[#266](https://github.com/opencloud-eu/desktop/pull/266)]

### 🐛 Bug Fixes

- OAuth: Only display user name in an error if we have one [[#355](https://github.com/opencloud-eu/desktop/pull/355)]
- Fix reuse of existing Space folders [[#311](https://github.com/opencloud-eu/desktop/pull/311)]
- Retry oauth refresh if wellknown request failed [[#310](https://github.com/opencloud-eu/desktop/pull/310)]
- Update KDSingleApplication to 1.2.0 [[#293](https://github.com/opencloud-eu/desktop/pull/293)]
- Fix casing of Spaces [[#272](https://github.com/opencloud-eu/desktop/pull/272)]
- Restart the client if the server url changed [[#254](https://github.com/opencloud-eu/desktop/pull/254)]
- Directly schedule sync once the etag changed [[#253](https://github.com/opencloud-eu/desktop/pull/253)]
- Update quota exeeded message [[#248](https://github.com/opencloud-eu/desktop/pull/248)]
- Fix sync location with manual setup [[#243](https://github.com/opencloud-eu/desktop/pull/243)]
- Properly handle `server_error` response from IDP [[#231](https://github.com/opencloud-eu/desktop/pull/231)]

### 📈 Enhancement

-  Remove settings update from connection validator, update settings only oce per hour [[#301](https://github.com/opencloud-eu/desktop/pull/301)]
- Handle return key for the url wizard page [[#300](https://github.com/opencloud-eu/desktop/pull/300)]
- Show profile images in Desktop Client [[#297](https://github.com/opencloud-eu/desktop/pull/297)]
- Enable native tooltips for the accounts on Qt >= 6.8.3 [[#255](https://github.com/opencloud-eu/desktop/pull/255)]
- Update dependencies to Qt 6.8.3 and OpenSSL 3.4.1 [[#252](https://github.com/opencloud-eu/desktop/pull/252)]
