package com.paperhome.launcher.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

// Paper Home palette — flat ink-on-paper, tuned for the Kaleido 3 panel.
// E Ink has no meaningful dark mode on this hardware, so the theme stays "paper".
val Paper = Color(0xFFF6F4EE)   // warm e-ink white
val Ink = Color(0xFF1B1A17)     // near-black ink
val Ink2 = Color(0xFF4F4D47)    // secondary ink
val Ink3 = Color(0xFF8B887F)    // tertiary / labels
val Line = Color(0xFFD9D5C9)    // hairline rule
val Accent = Color(0xFF5E6B4F)  // muted sage — survives the color layer

private val PaperColors = lightColorScheme(
    background = Paper,
    surface = Paper,
    onBackground = Ink,
    onSurface = Ink,
    primary = Accent,
)

@Composable
fun PaperHomeTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = PaperColors, content = content)
}
