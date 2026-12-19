# HPControl

[English](../README.md) · [简体中文](README.zh-CN.md) · [हिन्दी](README.hi.md) · **Español** · [العربية](README.ar.md) · [Français](README.fr.md) · [বাংলা](README.bn.md) · [Português](README.pt.md) · [Bahasa Indonesia](README.id.md) · [اردو](README.ur.md) · [Русский](README.ru.md)

Escanea documentos a doble cara con un alimentador de una sola cara, crea un PDF con texto que puedas buscar y consulta el nivel de tóner antes de imprimir. HPControl es una aplicación independiente para Windows 11 x64 y equipos HP compatibles.

**[Descargar el instalador](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64-Setup.exe)** · [EXE sin instalación](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64.exe) · [SHA256SUMS](https://github.com/beanbo/HPControl/releases/download/v1.1.0/SHA256SUMS) · [Todas las versiones](https://github.com/beanbo/HPControl/releases/latest)

![Vista general de HPControl con datos de ejemplo sobre el tóner, el papel, el contador de páginas y la cola de impresión](../docs/images/hpcontrol-overview.png)

## Primeros pasos

1. Instala la aplicación para tu usuario o ejecuta el EXE independiente. Los archivos no tienen firma digital. Antes de abrirlos, compara el hash SHA-256 del archivo elegido con el que figura en `SHA256SUMS`.
2. Agrega la impresora en Windows y selecciónala en **Devices**. Si la impresora de red no aparece, prueba **Connect by IP**. Para imprimir necesitas un controlador compatible con Windows.
3. Abre **Scan → Scanner** para previsualizar una página o importar una imagen. Guarda tu trabajo antes de salir. Al cerrar la ventana, HPControl permanece por defecto en la bandeja del sistema. Para salir, elige **Quit** en el menú del icono.

## Funciones

- **Escaneo a doble cara** — En **Scan → Two sides**, escanea los anversos, da la vuelta al montón y escanea los reversos. Comprueba el primer y el último par. Si hace falta, invierte el orden de los reversos o gíralos 180°. Solo se pueden combinar cuando coinciden las cantidades.
- **Documentos con búsqueda** — **Scan → OCR** reconoce texto en inglés y ruso en el equipo mediante Windows OCR. Revisa el nombre sugerido y el texto. Exporta un PDF con búsqueda, un TXT o un CSV. Comprueba las celdas de las tablas antes de usar los datos.
- **Copias de documentos de identidad** — **Scan → ID copy** coloca las dos caras de una tarjeta o dos páginas dobles de un pasaporte en una hoja A4. Ajusta el recorte y revisa la vista previa antes de guardar o imprimir.
- **Ahorro de tóner** — Pega una captura de pantalla oscura en **Print & queue → Economy print**. Compara la versión aclarada con la original, imprímela o guárdala en PNG. Los porcentajes indican la oscuridad media de la imagen.
- **Control de la impresora** — Consulta los niveles de tóner, el historial de consumo y las alertas. Cambia las preferencias de impresión, pausa trabajos o cancélalos.

## Atajo de escaneo rápido

Con HPControl en ejecución, `Ctrl+Shift+S` inicia el escaneo desde cualquier aplicación. En **Preferences → Quick scan shortcut**, escribe una combinación o pulsa **Record** y presiona las teclas. Pulsa **Apply** para guardarla. **Esc** cancela la captura. Desactiva el interruptor para conservar la combinación sin usarla. **Clear** la elimina y **Reset** recupera la predeterminada. Si Windows rechaza el nuevo atajo, el anterior sigue activo.

![Controles para grabar, aplicar, borrar y restablecer el atajo](../docs/images/hpcontrol-shortcut.png)

## Compatibilidad y datos

La interfaz está en inglés y ruso. El OCR requiere los componentes de idioma correspondientes de Windows. La detección y la consulta de estado se comprobaron con una HP Color Laser MFP 179fnw. Para las pruebas de escaneo e impresión se usaron trabajos simulados y una impresora virtual. La disponibilidad de eSCL, WIA, datos de consumibles y mantenimiento depende del modelo y del controlador.

Los ajustes y el historial de tóner se guardan en `%LOCALAPPDATA%\HPControl`. Los escaneos se guardan por defecto en `Pictures\HPControl Scans`. Usa una red local de confianza. Algunos protocolos de impresora usan HTTP sin cifrar. Las operaciones de mantenimiento con contraseña requieren un certificado HTTPS de confianza. HPControl no está afiliado a HP.

[Compilación y pruebas](../BUILDING.md) · [Informar de un problema](https://github.com/beanbo/HPControl/issues) · [Avisos de terceros](../THIRD-PARTY-NOTICES.txt)
