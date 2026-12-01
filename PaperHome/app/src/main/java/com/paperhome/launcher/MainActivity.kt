package com.paperhome.launcher

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import com.paperhome.launcher.ui.HomeScreen
import com.paperhome.launcher.ui.PaperHomeTheme

/**
 * The single Activity that acts as the home screen.
 * Declared with CATEGORY_HOME in AndroidManifest.xml.
 */
class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            PaperHomeTheme {
                // A launcher must never "exit" on Back — it's already home.
                // Consuming Back here keeps the user on the home screen.
                BackHandler(enabled = true) { /* intentionally do nothing */ }
                HomeScreen()
            }
        }
    }
}
