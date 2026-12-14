// Marca de la compilación: Selah Keys (iglesia) o Sonuskey (proyectos personales).
// Misma app; cambian el nombre, la carpeta de datos y los colores. Los presets de capa se comparten.
#pragma once

#if TEV_SONUSKEY
 #define TEV_APP_NAME     "Sonuskey"
 #define TEV_DATA_FOLDER  "Sonuskey"
 #define TEV_WINDOW_BG    0xff09080f
#else
 #define TEV_APP_NAME     "Selah Keys"
 #define TEV_DATA_FOLDER  "SelahKeys"
 #define TEV_WINDOW_BG    0xff0d1015
#endif
