param(
  [string]$AsrPort = "",
  [string]$UnoPort = "",
  [int]$Baud = 9600,
  [switch]$List,
  [switch]$ListenOnly,
  [string]$Inject = ""
)

$ErrorActionPreference = "Stop"

function Show-SerialPorts {
  $ports = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object
  if ($ports.Count -eq 0) {
    Write-Host "No serial ports found."
    return
  }

  Write-Host "Serial ports:"
  foreach ($port in $ports) {
    Write-Host "  $port"
  }
}

function New-SerialPort {
  param(
    [Parameter(Mandatory = $true)][string]$PortName,
    [Parameter(Mandatory = $true)][int]$PortBaud
  )

  $serial = [System.IO.Ports.SerialPort]::new(
    $PortName,
    $PortBaud,
    [System.IO.Ports.Parity]::None,
    8,
    [System.IO.Ports.StopBits]::One
  )
  $serial.Encoding = [System.Text.Encoding]::ASCII
  $serial.NewLine = "`n"
  $serial.ReadTimeout = 50
  $serial.WriteTimeout = 500
  return $serial
}

function Normalize-VoiceCommand {
  param([string]$Text)

  if (-not $Text) {
    return ""
  }

  $command = $Text.Trim()
  if (-not $command) {
    return ""
  }

  $upper = $command.ToUpperInvariant()
  if ($upper.StartsWith("V:") -or $upper.StartsWith("ASR:") -or $upper.StartsWith("VOICE:")) {
    return $upper
  }

  return ""
}

if ($List) {
  Show-SerialPorts
  exit 0
}

if (-not $AsrPort -or (-not $UnoPort -and -not $ListenOnly)) {
  Show-SerialPorts
  throw "Usage: .\asrpro_voice_bridge.ps1 -AsrPort COMx -UnoPort COMy [-Baud 9600], or -AsrPort COMx -ListenOnly"
}

$asr = New-SerialPort -PortName $AsrPort -PortBaud $Baud
$uno = $null
if (-not $ListenOnly) {
  $uno = New-SerialPort -PortName $UnoPort -PortBaud $Baud
}
$buffer = [System.Text.StringBuilder]::new()
$lastByteAt = Get-Date
$idleFlushMs = 180

try {
  $asr.Open()
  if ($uno) {
    $uno.Open()
  }
  Start-Sleep -Milliseconds 1200

  Write-Host "ASRPRO voice bridge started."
  Write-Host "  ASRPRO: $AsrPort @ $Baud"
  if ($ListenOnly) {
    Write-Host "  Mode  : Listen only"
  } else {
    Write-Host "  UNO-B : $UnoPort @ $Baud"
    Write-Host "Forwarding only V:, ASR:, or VOICE: commands. Press Ctrl+C to stop."
  }

  if ($Inject) {
    $command = Normalize-VoiceCommand $Inject
    if (-not $command) {
      throw "Injected command must start with V:, ASR:, or VOICE:."
    }
    if (-not $uno) {
      throw "Inject requires -UnoPort; it is not available in -ListenOnly mode."
    }
    $uno.WriteLine($command)
    Write-Host "INJECT -> UNO: $command"
  }

  while ($true) {
    try {
      while ($asr.BytesToRead -gt 0) {
        $char = [char]$asr.ReadChar()
        if ($char -eq "`r") {
          continue
        }

        if ($char -eq "`n") {
          $raw = $buffer.ToString()
          $null = $buffer.Clear()
          $command = Normalize-VoiceCommand $raw
          if ($command) {
            if ($uno) {
              $uno.WriteLine($command)
              Write-Host "ASR -> UNO: $command"
            } else {
              Write-Host "ASR: $command"
            }
          } elseif ($raw.Trim()) {
            Write-Host "ASR ignored: $($raw.Trim())"
          }
          continue
        }

        $null = $buffer.Append($char)
        $lastByteAt = Get-Date
      }
    } catch [System.TimeoutException] {
    }

    if ($buffer.Length -gt 0) {
      $ageMs = ((Get-Date) - $lastByteAt).TotalMilliseconds
      if ($ageMs -ge $idleFlushMs) {
        $raw = $buffer.ToString()
        $null = $buffer.Clear()
        $command = Normalize-VoiceCommand $raw
        if ($command) {
          if ($uno) {
            $uno.WriteLine($command)
            Write-Host "ASR -> UNO: $command"
          } else {
            Write-Host "ASR: $command"
          }
        } elseif ($raw.Trim()) {
          Write-Host "ASR ignored: $($raw.Trim())"
        }
      }
    }

    if ($uno -and $uno.BytesToRead -gt 0) {
      $reply = $uno.ReadExisting()
      if ($reply) {
        Write-Host -NoNewline $reply
      }
    }

    Start-Sleep -Milliseconds 20
  }
} finally {
  if ($asr.IsOpen) {
    $asr.Close()
  }
  if ($uno -and $uno.IsOpen) {
    $uno.Close()
  }
}
