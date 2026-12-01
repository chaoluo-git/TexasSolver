# Turns the error lines and the end of a log into error annotations, which are
# shown on the workflow run page (job logs can only be downloaded when signed in).
param(
    [Parameter(Mandatory)]
    [string]$Title,

    [Parameter(Mandatory)]
    [string]$Path,

    [int]$Tail = 60
)

function Format-Annotation([string]$Text) {
    return $Text.Replace('%', '%25').Replace("`r", '').Replace("`n", '%0A')
}

if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
    Write-Output "::error title=$Title::No log was written to $Path."
    return
}

# GitHub keeps at most 10 error annotations per step.
$errors = @(Select-String -LiteralPath $Path -Pattern '\berror\b' | Select-Object -First 6)
foreach ($match in $errors) {
    Write-Output "::error title=$Title (log line $($match.LineNumber))::$(Format-Annotation $match.Line)"
}
$last = (Get-Content -LiteralPath $Path -Tail $Tail) -join "`n"
Write-Output "::error title=$Title (last $Tail log lines)::$(Format-Annotation $last)"
