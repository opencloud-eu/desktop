# ensure sarif are in path
$env:PATH+="$([IO.Path]::PathSeparator)${HOME}/.cargo/bin/"

$clazyPlugin="ClazyClangTidy"

$extraArgs = @()

if($isWindows) {
    $clazyPlugin = $null
    #$clazy += ".dll" // don't use clazy on windows for now
} elseif($isLinux) {
    $clazyPlugin = "${env:KDEROOT}/lib/${clazyPlugin}.so"
    # the project was built wit gcc ensure craft clang finds the toolchain
    $extraArgs += @("-extra-arg=--gcc-toolchain=$($(Get-Item $(Get-command ${env:CXX}).Source).Directory.Parent)")
} else
{
    $clazyPlugin = "${env:KDEROOT}/lib/${clazyPlugin}.dylib"
}
$CLAZY_LEVEL0="clazy-overloaded-signal,clazy-connect-by-name,clazy-connect-non-signal,clazy-qstring-comparison-to-implicit-char,clazy-wrong-qevent-cast,clazy-lambda-in-connect,clazy-lambda-unique-connection,clazy-qdatetime-utc,clazy-qgetenv,clazy-qstring-insensitive-allocation,clazy-fully-qualified-moc-types,clazy-unused-non-trivial-variable,clazy-connect-not-normalized,clazy-mutable-container-key,clazy-qenums,clazy-qmap-with-pointer-key,clazy-qstring-ref,clazy-strict-iterators,clazy-writing-to-temporary,clazy-container-anti-pattern,clazy-qcolor-from-literal,clazy-qfileinfo-exists,clazy-qstring-arg,clazy-empty-qstringliteral,clazy-qt-macros,clazy-temporary-iterator,clazy-wrong-qglobalstatic,clazy-lowercase-qml-type-name,clazy-no-module-include,clazy-use-static-qregularexpression"
$CLAZY_LEVEL1="clazy-auto-unexpected-qstringbuilder,clazy-connect-3arg-lambda,clazy-const-signal-or-slot,clazy-detaching-temporary,clazy-foreach,clazy-incorrect-emit,clazy-install-event-filter,clazy-non-pod-global-static,clazy-post-event,clazy-qdeleteall,clazy-qlatin1string-non-ascii,clazy-qproperty-without-notify,clazy-qstring-left,clazy-range-loop-detach,clazy-range-loop-reference,clazy-returning-data-from-temporary,clazy-rule-of-two-soft,clazy-child-event-qobject-cast,clazy-virtual-signal,clazy-overridden-signal,clazy-qhash-namespace,clazy-skipped-base-method,clazy-readlock-detaching"
$CLAZY_LEVEL2="clazy-ctor-missing-parent-argument,clazy-base-class-event,clazy-copyable-polymorphic,clazy-function-args-by-ref,clazy-function-args-by-value,clazy-global-const-char-pointer,clazy-implicit-casts,clazy-missing-qobject-macro,clazy-missing-typeinfo,clazy-old-style-connect,clazy-qstring-allocations,clazy-returning-void-expression,clazy-rule-of-three,clazy-virtual-call-ctor,clazy-static-pmf"

if ($clazyPlugin)
{
    $clazyCommand = @("-load=${clazyPlugin}", "-checks=${CLAZY_LEVEL0},${CLAZY_LEVEL1},-overloaded-signal,qt-keywords")
} else {
    $clazyCommand = @()
}

$clangCommand = $clazyCommand + $extraArgs + @("-p",  "$env:BUILD_DIR")

Write-Host "Running run-clang-tidy ${clangCommand}"
run-clang-tidy @clangCommand | clang-tidy-sarif  | Tee-Object -Path "${env:GITHUB_WORKSPACE}/clang-tidy.sarif" | sarif-fmt

$sarifFile = "${env:GITHUB_WORKSPACE}/clang-tidy.sarif"
$workspacePrefix = ($env:GITHUB_WORKSPACE -replace '\\', '/') + '/'

$sarif = Get-Content -Raw -Path $sarifFile | ConvertFrom-Json
foreach ($run in $sarif.runs) {
    foreach ($result in $run.results) {
        foreach ($loc in $result.locations) {
            $uri = $loc.physicalLocation.artifactLocation.uri
            if ($uri) {
                if ([IO.Path]::IsPathRooted($uri)) {
                    $uri = [IO.Path]::GetFullPath($uri)
                }
                $uri = $uri -replace '\\', '/'
                $loc.physicalLocation.artifactLocation.uri = $uri -replace "^$([regex]::Escape($workspacePrefix))", ""
            }
        }
    }
}
$sarif | ConvertTo-Json -Depth 100 | Set-Content -Path $sarifFile
