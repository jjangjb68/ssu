param(
    [Parameter(Mandatory = $true)]
    [string]$EvaluationDir,

    [string]$OutputDir = ""
)

$ErrorActionPreference = 'Stop'

if (-not $OutputDir) {
    $OutputDir = Join-Path $EvaluationDir "charts"
}

$summaryPath = Join-Path $EvaluationDir "evaluation_summary.csv"
if (-not (Test-Path -LiteralPath $summaryPath)) {
    throw "Missing evaluation_summary.csv in $EvaluationDir"
}

New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null

$rows = Import-Csv -LiteralPath $summaryPath
$algorithmOrder = @(
    "STATIC",
    "MYOPIC",
    "PARTIAL_RS",
    "FULL_RS",
    "PROPOSED"
)

function To-Double {
    param([object]$Value)
    if ($null -eq $Value -or "$Value" -eq "") {
        return 0.0
    }
    return [double]::Parse(
        [string]$Value,
        [System.Globalization.CultureInfo]::InvariantCulture
    )
}

function Format-Number {
    param(
        [double]$Value,
        [string]$Format = "N2"
    )
    return $Value.ToString($Format, [System.Globalization.CultureInfo]::InvariantCulture)
}

function Html-Escape {
    param([string]$Value)
    return [System.Security.SecurityElement]::Escape($Value)
}

function Weighted-Mean {
    param(
        [object[]]$Rows,
        [string]$Column
    )
    $numerator = 0.0
    $denominator = 0.0
    foreach ($row in $Rows) {
        $weight = To-Double $row.valid_n
        if ($weight -le 0) {
            $weight = To-Double $row.completed_n
        }
        if ($weight -le 0) {
            continue
        }
        $numerator += (To-Double $row.$Column) * $weight
        $denominator += $weight
    }
    if ($denominator -eq 0) {
        return 0.0
    }
    return $numerator / $denominator
}

function Aggregate-By-Config {
    param(
        [object[]]$Rows,
        [string[]]$Order
    )
    $result = @()
    foreach ($configId in $Order) {
        $groupRows = @($Rows | Where-Object { $_.algorithm_config_id -eq $configId })
        if ($groupRows.Count -eq 0) {
            continue
        }
        $validN = 0
        foreach ($row in $groupRows) {
            $validN += [int](To-Double $row.valid_n)
        }
        $result += [pscustomobject]@{
            algorithm_config_id       = $configId
            valid_n                   = $validN
            total_cost_mean           = Weighted-Mean $groupRows "total_cost_mean"
            sla_ratio_mean            = Weighted-Mean $groupRows "sla_ratio_mean"
            mean_response_hours_mean  = Weighted-Mean $groupRows "mean_response_hours_mean"
            suitability_mean          = Weighted-Mean $groupRows "suitability_mean"
            schedule_change_ratio_mean = Weighted-Mean $groupRows "schedule_change_ratio_mean"
            runtime_ms_mean           = Weighted-Mean $groupRows "runtime_ms_mean"
        }
    }
    return $result
}

function Write-BarChartSvg {
    param(
        [string]$Title,
        [object[]]$Data,
        [string]$LabelColumn,
        [string]$ValueColumn,
        [string]$OutputPath,
        [string]$Unit = "",
        [string]$Format = "N2",
        [switch]$Percent
    )

    if ($Data.Count -eq 0) {
        return
    }

    $width = 980
    $barHeight = 34
    $gap = 12
    $top = 62
    $left = 230
    $right = 120
    $bottom = 52
    $plotWidth = $width - $left - $right
    $height = $top + $bottom + (($barHeight + $gap) * $Data.Count)

    $maxValue = 0.0
    foreach ($item in $Data) {
        $value = To-Double $item.$ValueColumn
        if ($value -gt $maxValue) {
            $maxValue = $value
        }
    }
    if ($maxValue -le 0) {
        $maxValue = 1.0
    }
    $axisMax = $maxValue * 1.12

    $svg = New-Object System.Collections.Generic.List[string]
    $svg.Add("<svg xmlns=`"http://www.w3.org/2000/svg`" width=`"$width`" height=`"$height`" viewBox=`"0 0 $width $height`" role=`"img`" aria-label=`"$(Html-Escape $Title)`">")
    $svg.Add("<title>$(Html-Escape $Title)</title>")
    $svg.Add("<rect x=`"0`" y=`"0`" width=`"$width`" height=`"$height`" fill=`"white`"/>")
    $svg.Add("<text x=`"24`" y=`"34`" font-family=`"Arial, sans-serif`" font-size=`"20`" font-weight=`"600`" fill=`"#111827`">$(Html-Escape $Title)</text>")
    $svg.Add("<line x1=`"$left`" y1=`"$($top - 14)`" x2=`"$left`" y2=`"$($height - $bottom + 6)`" stroke=`"#9ca3af`" stroke-width=`"1`"/>")

    for ($tick = 0; $tick -le 4; $tick++) {
        $tickValue = $axisMax * $tick / 4.0
        $x = $left + ($plotWidth * $tick / 4.0)
        $label = if ($Percent) {
            Format-Number ($tickValue * 100.0) "N0"
        } else {
            Format-Number $tickValue $Format
        }
        $svg.Add("<line x1=`"$x`" y1=`"$($top - 14)`" x2=`"$x`" y2=`"$($height - $bottom + 6)`" stroke=`"#e5e7eb`" stroke-width=`"1`"/>")
        $svg.Add("<text x=`"$x`" y=`"$($height - 18)`" text-anchor=`"middle`" font-family=`"Arial, sans-serif`" font-size=`"12`" fill=`"#4b5563`">$(Html-Escape $label)</text>")
    }

    for ($i = 0; $i -lt $Data.Count; $i++) {
        $item = $Data[$i]
        $label = [string]$item.$LabelColumn
        $value = To-Double $item.$ValueColumn
        $barWidth = [Math]::Max(1.0, $plotWidth * ($value / $axisMax))
        $y = $top + ($i * ($barHeight + $gap))
        $centerY = $y + ($barHeight / 2.0) + 5
        $valueLabel = if ($Percent) {
            "$(Format-Number ($value * 100.0) "N1")%"
        } else {
            "$(Format-Number $value $Format)$Unit"
        }

        $svg.Add("<text x=`"$($left - 14)`" y=`"$centerY`" text-anchor=`"end`" font-family=`"Arial, sans-serif`" font-size=`"13`" fill=`"#111827`">$(Html-Escape $label)</text>")
        $svg.Add("<rect x=`"$left`" y=`"$y`" width=`"$barWidth`" height=`"$barHeight`" fill=`"#2563eb`"/>")
        $svg.Add("<text x=`"$($left + $barWidth + 8)`" y=`"$centerY`" font-family=`"Arial, sans-serif`" font-size=`"13`" fill=`"#111827`">$(Html-Escape $valueLabel)</text>")
    }

    $axisTitle = if ($Percent) { "percent" } else { $Unit.Trim() }
    if ($axisTitle) {
        $svg.Add("<text x=`"$($left + $plotWidth / 2)`" y=`"$($height - 2)`" text-anchor=`"middle`" font-family=`"Arial, sans-serif`" font-size=`"12`" fill=`"#4b5563`">$(Html-Escape $axisTitle)</text>")
    }
    $svg.Add("</svg>")
    Set-Content -LiteralPath $OutputPath -Encoding UTF8 -Value ($svg -join [Environment]::NewLine)
}

function Write-MarkdownTable {
    param(
        [object[]]$Data,
        [string]$Title,
        [string[]]$Columns
    )
    $lines = New-Object System.Collections.Generic.List[string]
    $lines.Add("## $Title")
    $lines.Add("")
    $header = ($Columns -join " | ")
    $separator = (($Columns | ForEach-Object { "---" }) -join " | ")
    $lines.Add("| $header |")
    $lines.Add("| $separator |")
    foreach ($item in $Data) {
        $cells = @()
        foreach ($column in $Columns) {
            $value = $item.$column
            if ($value -is [double]) {
                $cells += (Format-Number $value "N4")
            } else {
                $cells += [string]$value
            }
        }
        $lines.Add("| $($cells -join " | ") |")
    }
    $lines.Add("")
    return $lines
}

$primaryRows = @($rows | Where-Object {
    $_.family -ne "ablation" -and
    $_.family -ne "activation" -and
    $algorithmOrder -contains $_.algorithm_config_id
})
$primary = @(Aggregate-By-Config $primaryRows $algorithmOrder)

$ablationOrder = @(
    "ABL_NO_SUIT_PRIORITY",
    "ABL_NO_INT_H",
    "ABL_NO_PARTIAL",
    "ABL_NO_FULL",
    "ABL_NO_IMPROVE",
    "ABL_NO_STABILITY"
)
$ablationRows = @($rows | Where-Object { $_.family -eq "ablation" })
$ablation = @(Aggregate-By-Config $ablationRows $ablationOrder)

$activationOrder = @("PARTIAL_RS", "ABL_NO_PARTIAL", "PROPOSED")
$activationRows = @($rows | Where-Object { $_.family -eq "activation" })
$activation = @(Aggregate-By-Config $activationRows $activationOrder)

Write-BarChartSvg `
    -Title "Primary scenarios: mean total cost by algorithm" `
    -Data $primary `
    -LabelColumn "algorithm_config_id" `
    -ValueColumn "total_cost_mean" `
    -OutputPath (Join-Path $OutputDir "primary-total-cost.svg") `
    -Format "N0"

Write-BarChartSvg `
    -Title "Primary scenarios: SLA compliance by algorithm" `
    -Data $primary `
    -LabelColumn "algorithm_config_id" `
    -ValueColumn "sla_ratio_mean" `
    -OutputPath (Join-Path $OutputDir "primary-sla-compliance.svg") `
    -Percent

Write-BarChartSvg `
    -Title "Primary scenarios: mean emergency response time" `
    -Data $primary `
    -LabelColumn "algorithm_config_id" `
    -ValueColumn "mean_response_hours_mean" `
    -OutputPath (Join-Path $OutputDir "primary-response-hours.svg") `
    -Unit " h" `
    -Format "N2"

Write-BarChartSvg `
    -Title "Primary scenarios: schedule change ratio" `
    -Data $primary `
    -LabelColumn "algorithm_config_id" `
    -ValueColumn "schedule_change_ratio_mean" `
    -OutputPath (Join-Path $OutputDir "primary-schedule-change.svg") `
    -Percent

Write-BarChartSvg `
    -Title "Primary scenarios: runtime" `
    -Data $primary `
    -LabelColumn "algorithm_config_id" `
    -ValueColumn "runtime_ms_mean" `
    -OutputPath (Join-Path $OutputDir "primary-runtime-ms.svg") `
    -Unit " ms" `
    -Format "N1"

Write-BarChartSvg `
    -Title "Ablation scenarios: mean total cost" `
    -Data $ablation `
    -LabelColumn "algorithm_config_id" `
    -ValueColumn "total_cost_mean" `
    -OutputPath (Join-Path $OutputDir "ablation-total-cost.svg") `
    -Format "N0"

Write-BarChartSvg `
    -Title "Ablation scenarios: schedule change ratio" `
    -Data $ablation `
    -LabelColumn "algorithm_config_id" `
    -ValueColumn "schedule_change_ratio_mean" `
    -OutputPath (Join-Path $OutputDir "ablation-schedule-change.svg") `
    -Percent

Write-BarChartSvg `
    -Title "Activation stress: mean total cost" `
    -Data $activation `
    -LabelColumn "algorithm_config_id" `
    -ValueColumn "total_cost_mean" `
    -OutputPath (Join-Path $OutputDir "activation-total-cost.svg") `
    -Format "N0"

Write-BarChartSvg `
    -Title "Activation stress: schedule change ratio" `
    -Data $activation `
    -LabelColumn "algorithm_config_id" `
    -ValueColumn "schedule_change_ratio_mean" `
    -OutputPath (Join-Path $OutputDir "activation-schedule-change.svg") `
    -Percent

$report = New-Object System.Collections.Generic.List[string]
$report.Add("# Evaluation Chart Summary")
$report.Add("")
$report.Add("- Source: $summaryPath")
$report.Add("- Output: $OutputDir")
$report.Add("- Primary scenarios exclude ablation and activation families.")
$report.Add("- Values are valid-run weighted means of scenario-level means.")
$report.Add("")
$report.AddRange([string[]](Write-MarkdownTable $primary "Primary Algorithm Summary" @(
    "algorithm_config_id",
    "valid_n",
    "total_cost_mean",
    "sla_ratio_mean",
    "mean_response_hours_mean",
    "schedule_change_ratio_mean",
    "runtime_ms_mean"
)))
$report.AddRange([string[]](Write-MarkdownTable $ablation "Ablation Summary" @(
    "algorithm_config_id",
    "valid_n",
    "total_cost_mean",
    "sla_ratio_mean",
    "mean_response_hours_mean",
    "schedule_change_ratio_mean",
    "runtime_ms_mean"
)))
$report.AddRange([string[]](Write-MarkdownTable $activation "Activation Stress Summary" @(
    "algorithm_config_id",
    "valid_n",
    "total_cost_mean",
    "sla_ratio_mean",
    "mean_response_hours_mean",
    "schedule_change_ratio_mean",
    "runtime_ms_mean"
)))

$reportPath = Join-Path $OutputDir "evaluation_chart_summary.md"
Set-Content -LiteralPath $reportPath -Encoding UTF8 -Value ($report -join [Environment]::NewLine)

Write-Host "charts_output=$OutputDir"
Write-Host "summary_report=$reportPath"


