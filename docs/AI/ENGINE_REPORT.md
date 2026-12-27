# Informe del motor: qué es Lunex hoy, qué le falta y hacia dónde llevarlo

Escrito el 24-12-2026, al terminar TOLLWORKS, el primer juego completo hecho con Lunex. Commit de partida: `c529ae1`, con los PR #305 a #311 dentro.

Los demás documentos de esta carpeta dicen cómo es el motor. Este dice **qué hacer con él**. Está en español porque es para decidir, no para consultar una API.

**Cómo leerlo.** El apartado 1 es el resumen. El 5 es la lista de lo que falta, con prueba. El 9 es el plan por fases. Lo demás explica de dónde sale cada cosa.

**Qué valor tiene cada afirmación:**

| Marca | Significa |
|---|---|
| **Medido** | Hay una cifra, tomada en el equipo del apartado 4 |
| **Ejecutado** | Se vio pasar con el juego o con un proyecto de prueba |
| **Código** | Se leyó en la fuente; no se ha ejecutado para comprobarlo |
| **Opinión** | Juicio mío, discutible |

---

## 0. Lo que ya se ha arreglado desde que se escribió

El mismo 24-12-2026 se arregló lo que el juego había destapado. Los apartados siguientes se dejan como estaban, porque son la foto de partida; esto es lo que ya no vale de ellos.

| Tarea del apartado 9 | Qué hay ahora | Prueba |
|---|---|---|
| A1 | Las entidades comparten modelo y material en memoria (`MeshAsset::LoadShared`, `MaterialRegistry::LoadCurrent`). Quien cambia su malla pide una copia (`MeshComponent::OwnModel`) | Medido: de 597 modelos leídos a 181 |
| A2, A3 | En OpenGL un shader por código, no por material, y los de la escena se compilan al cargarla | Medido, tres veces: hasta el segundo fotograma, de 22,8 a 6,7 s en OpenGL y de 14,8 a 10,7 s en Vulkan |
| C1 a C4 | `input.WasKeyPressed`, `scene.Create`, `scene.Instantiate`, `scene.Destroy`, `Hit::Bone`, `nav.SetSpeed`, `nav.SetEnabled`, `nav.IsOnMesh` | Escena "ScriptApi" del proyecto de referencia |
| C5 | `character.SetHeight`, `SetVelocity`, `SetGravityScale` | La misma escena: pasa agachado por un hueco y ahí no puede levantarse |
| C6 | El barrido de cápsula ignora los contactos que no se oponen al movimiento | `Lunex-Tests`, suite Physics |
| C7 | `ISceneSystem::OnRuntimePrepare`: navegación, secuencias y mezclador listos antes del primer `Start` | La misma escena |
| C8, en parte | El peso se aplica al paso y un objetivo inalcanzable se acerca al alcance | Suite IKSolver. Queda la cizalla entre dos huesos estirados y doblados |
| C9 | `Render.PathTracerAvailable`, `Render.DlssAvailable`, `profiler` | La misma escena |
| C12 | Las cajas de impacto no hacen pareja entre sí ni con lo que no se mueve por física | Suite Physics |
| G-17, G-11 | `ui.Show` y `ui.Hide` valen para un lienzo entero; el modelo de un `MeshComponent` antiguo admite ruta relativa | La misma escena |

**Un fallo que no estaba en la lista y salió al probar:** el juego exportado nunca cerraba el fotograma del perfilador, así que `profiler` no daba nada y las secciones de cada fotograma se quedaban en memoria (Código: es poco por fotograma; en 60 s no se distingue del ruido al medir). Arreglado en `Lunex-Runtime/src/RuntimeLayer.cpp`.

**Después, el 25-12-2026,** con una auditoría de TOLLWORKS hecha desde el editor:

| Tarea | Qué hay ahora | Prueba |
|---|---|---|
| A4 | La configuración Debug vuelve a compilar (llevaba tiempo sin hacerlo) y sus asserts saltan | Karnstadt abierto, simulado y parado en Debug, en las dos API, sin ninguno |
| A5 | Pregunta por los cambios sin guardar, autoguardado con recuperación, papelera | Pruebas de clics del editor y suite EditorSafety |
| A6 | `check_saving` en la consola del editor: cada valor de cada componente, y cada entidad de la escena, ida y vuelta | 458 valores y 2896 entidades: no se pierde nada |
| F, en parte | Atajos desde cualquier panel (Ctrl+S o Supr no hacían nada fuera del visor), copiar y pegar entidades, escena inicial, búsqueda en subcarpetas y en toda la jerarquía, consola con filtros, línea de tiempo que vuelve, menús sin entradas muertas | Pruebas de clics |
| Rendimiento del editor y del juego | Buscar una entidad por su ID ya no recorre la escena entera; se hacía para el padre de cada objeto dibujado | Bench25, 3 rondas intercaladas: CPU del render de 6,9 a 4,7 ms por fotograma |
| B4 | Niveles de calidad: Baja, Media, Alta, Ultra o a medida, en los ajustes del proyecto, en `Quality.Level` desde un script y en los perfiles de build. Vulkan obedece ahora las sombras de la escena (resolución, cascadas, distancia), que antes ignoraba | Suite Quality; escena "Quality" en las dos API; la imagen en Alta es la de antes. GPU en la plaza con 25 enemigos a la vista (1080p, mediana de 3 rondas, RTX 4070 Laptop): ráster Baja 13,6 ms, Media 17,3, Alta 19,2, Ultra 27,1; trazado con DLSS en modo Quality, Baja 17,5 ms, Media 22,2, Alta 27,4. La meta de la fase B (Baja, la mitad que Alta) no se cumple: 71 % en ráster y 64 % trazado |
| B5 | La niebla del ráster en Vulkan se calcula en una rejilla de la vista (columnas de 8 píxeles, 64 cortes en Alta) y se promedia entre fotogramas, en vez de recorrerse por píxel | Misma plaza, con y sin el cambio intercalados: el paso de la niebla baja de 4,65 a 0,35 ms en Alta; la GPU entera, de 19,2 a 14,7 ms (Baja 12,2, Media 14,2, Ultra 20,3). Imagen casi igual: los halos pegados a una lámpara salen algo más suaves. TOLLWORKS: 9, 25 y 5 comprobaciones, 0 fallos |
| B7 | Escalado temporal propio en el ráster de Vulkan, para cualquier tarjeta (`AntiAliasing` = 4; sustituye también a DLSS donde no puede ejecutarse). Los niveles Baja y Media dibujan a menos resolución con cualquiera de los dos escaladores, y las texturas se leen con el nivel de detalle de la imagen final | Misma plaza, 25 enemigos, 1080p, modo Quality, mediana de 3 rondas: con el propio, Baja 8,2 ms, Media 11,7, Alta 13,1, Ultra 18,9; con DLSS, 10,9, 12,9, 15,1 y 19,7. El paso propio cuesta unos 0,35 ms y el de DLSS unos 1,5. Probado sin las DLL de DLSS, sin errores de validación propios. TOLLWORKS: 25 comprobaciones en Vulkan y 5 en OpenGL, 0 fallos. La meta de la fase B (Baja, la mitad que Alta) sigue sin cumplirse: 62 % con el propio y 72 % con DLSS |
| B8 | Panel View > Scene Cost: modelos, texturas y luces de más a menos coste, con consejos; un clic elige quién los usa | Pruebas de clics en Karnstadt |
| Validación de Vulkan | El juego en ráster daba dos errores por fotograma (un tiempo de GPU sin reiniciar y las IDs de entidad con filtro lineal al usar DLSS) | La misma escena, con validación: ninguno del motor mientras corre |
| C11 | Tablas de datos (`.ludata`): rejilla en el editor, `data.Open` en scripts, nodos de blueprint, copiar y pegar con una hoja de cálculo | Suite DataTable; escena "Data" en las dos API y en un juego exportado; editar en Play se ve al momento |
| F, recarga de scripts | Guardar un script con la partida en marcha lo cambia sin parar: conserva las variables públicas cambiadas y las de `KeepVar`. El compilador ya no deja el juego sin DLL mientras trabaja ni pierde lo guardado a mitad. Mirar los archivos pasó a un hilo de trabajo | Suite ScriptReload; un script editado 4 veces en una partida, una con error; en TOLLWORKS, mirar los archivos costaba 16,5 ms cada segundo en el hilo principal y ahora 0,3 |

A7 y C10 están hechos en sus propias ramas (`Build/render-smoke` y `Scripting/say-what-fails`).

---

## 1. Resumen

**Lunex ya sirve para hacer un juego.** TOLLWORKS tiene mapa, jefe, rondas sin fin, 243 clips de animación, voces, menú, opciones, guardado y un ejecutable, y todo pasa por la API pública.

**No le faltan funciones grandes: le falta escala y remate.** Los sistemas que en teoría son difíciles (grafo de animación, rigs, trazado de rayos, DLSS, navegación, nodos) están y funcionan. Lo que frena es más básico: dibujar muchos objetos, cargar deprisa, no dar tirones y no obligar al juego a rodear huecos pequeños.

Los cinco problemas que más pesan, en orden:

| # | Problema | Prueba | Fase |
|---|---|---|---|
| 1 | **Cargar una escena congela el juego de 8 a 10 segundos.** Cada entidad vuelve a leer y procesar su modelo y su material aunque otra ya los tenga | Medido: 557 lecturas de unos 150 modelos y 1247 de materiales | A |
| 2 | **OpenGL da tirones de hasta 1,6 s** al girar la cámara: compila el mismo shader una vez por material | Medido: 1755 compilaciones de 26 shaders distintos | A |
| 3 | **Una llamada de dibujo por malla**, sin instancias, sin niveles de detalle para la cámara y sin descartar lo que queda tapado | Medido: en la plaza, 263 llamadas para la cámara y 3091 para las sombras. Hubo que simplificar 19 modelos fuera del motor | B |
| 4 | **La API de scripts obliga a rodeos** en cosas pequeñas y diarias: tecla recién pulsada, crear una entidad, velocidad de un agente, qué hueso tocó una bala | Ejecutado: 25 huecos abiertos en el registro | C |
| 5 | **Casi nada tiene prueba automática.** Render, escenas, assets, blueprints y editor no tienen ninguna en el repositorio | Código: 11 suites, ninguna de esas áreas | A, y todas |

**Qué haría yo primero (opinión).** Los puntos 1 y 2 son dos cachés. Son el trabajo más pequeño de este informe y lo que más se nota al jugar.

**Qué no haría:** añadir otro sistema grande antes de cerrar las fases A, B y C.

---

## 2. Con qué se ha escrito

| Fuente | Qué aporta |
|---|---|
| TOLLWORKS | 41 ficheros de script (5671 líneas), 222 mallas, 187 materiales, 20 grafos de animación, 313 sonidos, 53 escenas, 479 MB de assets. El mapa tiene 1156 entidades, 625 con malla y 119 luces |
| Siete PR del motor (#305 a #311) | Lo que el juego necesitó para poder existir |
| El registro de huecos del juego (`ENGINE_GAPS.md`) | De G-01 a G-32; siete ya resueltos |
| [Limitaciones conocidas](KNOWN_LIMITATIONS.md) | La auditoría del código del 22-12-2026 |
| El código | Lo de render, carga, física y navegación se ha vuelto a buscar hoy. Lo del editor y las plataformas viene de la auditoría del 22-12-2026 |

**Un sesgo que hay que tener presente.** El juego lo ha hecho una IA generando las escenas y los assets con programas de Python que escriben los ficheros de Lunex. El editor se usó poco: para exportar, medir y comprobar. Por eso este informe es fuerte en formatos, API, render y rendimiento, y **flojo en la comodidad del editor**. Eso solo lo puede juzgar una persona trabajando en él varios días.

---

## 3. Estado por áreas

Nota de 1 a 5 según lo fácil que fue usarlo en un juego de verdad (opinión, con el motivo al lado).

| Área | Nota | Por qué |
|---|---|---|
| Animación | 5 | Grafos, capas, montajes, eventos, retarget y ragdoll han llevado a cuatro personajes, seis enemigos y un jefe. Lo mejor del motor |
| Render en Vulkan: calidad | 4 | Luz trazada, niebla, sombras, DLSS. Se ve bien. Sin calcomanías |
| Trazado de rayos | 4 | Funciona en el juego y en el ejecutable, con muestras elegibles. Falta poder preguntar si el equipo lo soporta |
| Audio | 4 | Buses, oclusión, reverberación y música por capas. Nadie lo ha juzgado de oído |
| Navegación e IA | 4 | Malla, multitudes, percepción y árboles. Faltan mandos: velocidad, activar y desactivar |
| Cinemáticas | 4 | La presentación del jefe es una secuencia de Lunex, con cámara, sonido y tecla de saltar |
| Interfaz de juego | 4 | HUD, menús y opciones completos. Pequeñas trampas con los lienzos |
| Exportar | 4 | Un comando y unos 25 s. Solo para el sistema en el que corre el editor |
| Guardado y opciones | 4 | Sirven. La versión del guardado no se comprueba |
| Geometry Nodes | 3 | El grafo de ladrillos sueltos del mapa se evalúa al empezar y sale bien. Escribirlo a mano fuera del editor es laborioso |
| Física 3D | 3 | Sólida para chocar y lanzar rayos. El controlador de personaje no se puede ajustar |
| API de scripts | 3 | Amplia (35 grupos de funciones), con ausencias raras en lo más básico |
| Render en Vulkan: escala | 2 | Una llamada por malla, sin niveles de detalle ni oclusión |
| Render en OpenGL | 2 | Le faltan muchos efectos y da tirones |
| Carga de escenas | 1 | Bloquea el juego y repite trabajo |
| Pruebas automáticas | 2 | Buenas donde las hay; no las hay donde más se rompe |

---

## 4. Medidas

Equipo: Intel Core i9-13900H, 32 GB, NVIDIA RTX 4070 Laptop de 8 GB (controlador 610.78), Windows 11. Vulkan y OpenGL a 1920×1080, motor en Release, opciones de fábrica del juego (DLSS en Calidad con Vulkan).

### Enemigos en pantalla

Escenas de prueba con 10, 25, 50 y 100 enemigos alrededor del jugador, que gira despacio.

| Enemigos | Vulkan: media | p99 | peor | OpenGL: media | p99 | peor | Trazado de rayos*: media | p99 | Script del juego |
|---|---|---|---|---|---|---|---|---|---|
| 10 | **17,6** | 27,4 | 30,4 | **26,1** | 120,6 | 229,7 | 18,1 | 26,7 | 0,32 |
| 25 | **18,9** | 28,3 | 42,2 | **28,2** | 144,0 | 271,3 | 18,4 | 27,8 | 0,45 |
| 50 | **22,7** | 34,6 | 40,7 | **33,6** | 156,2 | 300,4 | 21,7 | 34,4 | 0,83 |
| 100 | **33,4** | 52,8 | 55,1 | **50,2** | 203,9 | 248,3 | sin medir |  | 1,48 |

Milisegundos por fotograma, durante unos 15 s. Vulkan: dos pasadas; las demás, una. \* A 1024×640, 4 muestras y DLSS: no se compara con las otras columnas.

**Antes de separar las capas de colisión**, el mismo Vulkan daba 18,2, 19,4, 25,3 y 52,8 ms (tres pasadas). Con 100 enemigos, **de 52,8 a 33,4 ms** por un número del proyecto; en OpenGL, de 103,1 a 50,2.

**Qué dicen:** el script del juego casi no pesa. Hasta 25 enemigos manda la tarjeta gráfica; a partir de 50, la CPU. En OpenGL la media engaña: los tirones por compilar shaders suben el p99 a más de 120 ms incluso con 10.

### Dónde se va el tiempo de CPU

| Sistema | 25 enemigos | 100 enemigos | 100, antes del cambio |
|---|---|---|---|
| Preparar el dibujo | 8,67 | 11,83 | 11,84 |
| Física | 2,47 | 11,16 | 38,36 |
| Animación | 2,14 | 3,46 | 4,45 |
| Cajas de impacto y cadáveres | 1,00 | 2,88 | 2,81 |
| Script del juego | 0,52 | 1,87 | 1,90 |
| Navegación | 0,47 | 1,71 | 1,55 |
| Percepción | 0,04 | 0,28 | 0,64 |
| Etiquetas y contactos | 0,06 | 0,19 | 0,72 |

Milisegundos de CPU en un instante del combate, con Vulkan (herramienta `LUNEX_SOAK` del editor). Es una muestra de cada uno: vale para ver quién pesa, no para comparar décimas.

- **Preparar el dibujo cuesta 8,7 ms aunque haya pocos enemigos.** Lo más probable es que sean las 3000 y pico llamadas de la plaza; no se ha desglosado. Es lo que atacarían las instancias.
  - **Corrección (2026-12-25):** desglosado con un muestreador de pilas en Bench25, enviar las sombras del sol es solo un 3 % de la CPU. Lo caro era buscar entidades por identificador recorriendo la escena: con un índice, preparar el dibujo pasó de 6,9 a 4,7 ms (tres rondas alternas). Las instancias siguen sirviendo para escenas con miles de objetos, pero no son la mejora de CPU que decía este informe.
- **La física sigue siendo cara con 100**, ya sin choques entre enemigos: cada uno lleva sus cajas de impacto como cuerpos del mundo físico. Al empezar esa escena hay 2557 cuerpos.
  - **Corregido después (2026-12-25):** casi todas las parejas eran cajas de impacto contra los triángulos del nivel, que no pueden empujarse. Ya no se forman.

### Dónde se va el tiempo de GPU

Mediana en milisegundos, Vulkan, tres vistas fijas, tras simplificar los modelos.

| Pasada | Plaza | Cocheras | Arena del jefe |
|---|---|---|---|
| **Total** | **14,54** | **12,09** | **9,49** |
| Niebla volumétrica | 4,03 | 3,21 | 3,24 |
| Geometría | 3,13 | 2,46 | 0,61 |
| Luz trazada | 1,88 | 1,62 | 1,61 |
| Sombra del sol | 1,84 | 1,89 | 1,05 |
| Iluminación | 1,29 | 1,22 | 1,07 |
| DLSS | 1,16 | 1,16 | 1,16 |

Cuatro lecturas:

- **La niebla es la pasada más cara.** Hace un número fijo de pasos por píxel, a media resolución, y el juego no puede bajarlo: solo apagarla.
- **Quitar triángulos funcionó porque el motor no lo hace solo.** De 1,67 a 0,64 millones: la plaza bajó de 16,30 a 14,54 ms.
- **Las sombras hacen doce veces más llamadas que la cámara**: 3091 frente a 263. Es donde más ganarían las instancias (en CPU menos de lo que se creía: véase la corrección de arriba).
- **Sin DLSS la plaza cuesta 25,33 ms.** Quien no tenga una NVIDIA RTX no tiene ningún escalado equivalente.

### Partida larga

Cien campanadas seguidas con sus rondas de Zánganos, a 2,5 veces la velocidad y con tres enemigos por campanada: 5 minutos sin un solo atasco. La memoria pasó de 3,60 a 3,71 GB, casi todo en los dos primeros minutos, y la de la tarjeta se quedó en 1,92 GB. **No se ha hecho** una partida de horas a velocidad normal.

---

## 5. Qué le falta

Ordenado por área. **Peso** dice cuánto estorba a un juego como el que se ha hecho.

### 5.1 Carga y memoria

| Falta | Prueba | Peso |
|---|---|---|
| Compartir modelos y materiales ya cargados | Medido y código: `MeshAsset::LoadFromFile` y `MaterialAsset::LoadFromFile` se llaman por entidad en `Lunex/src/Scene/Serialization/RenderComponentSerializers.cpp`. La malla de la GPU sí se comparte | **Alto** |
| Cargar una escena sin parar el juego | **Resuelto en D1** (`PreloadScene`). Antes, el cambio de escena se hacía entero en un fotograma | **Alto** |
| Pantalla de carga con progreso | **Resuelto** (`Lunex/src/Scene/SceneChange.h`). Antes: el juego baja un telón antes de congelarse, porque no puede animar nada durante la carga | Medio |
| Cargar una escena dentro de otra, o descargar un trozo | Código: no existe. El campanario del jefe tuvo que ser otra escena, y la partida se pasa a mano de una a otra | Medio |
| Una caché de modelos ya procesados | Medido: 1528 procesados de malla en cada carga | Alto |
| Hornear la malla de navegación fuera del editor | Medido: de 276 a 380 ms en cada arranque. Solo se hornea con un botón del editor | Bajo |
| Escenas en binario | Código: `SceneSerializer::SerializeRuntime` está vacío | Bajo, salvo que una medida diga otra cosa |
| Texturas por partes (streaming) | Código: no existe. Aquí caben: 1,9 GB de 8 | Medio en mapas mayores |

### 5.2 Rendimiento del render

| Falta | Prueba | Peso |
|---|---|---|
| Instancias: dibujar de una vez las mallas iguales | Código: `Lunex/src/Renderer/Vulkan/SceneRenderer/Passes/PassContext.cpp:126` dibuja siempre una. Medido en la plaza: 263 llamadas para la cámara y **3091 para las sombras** | **Alto** |
| Niveles de detalle para la cámara | Código: solo hay una versión reducida, automática, para sombras (`Lunex/src/Renderer/Shadows/ShadowLod.h`) | **Alto** |
| Descartar lo tapado por otros objetos | Código: solo se descarta lo que queda fuera de la vista | Alto en una ciudad |
| Compartir shaders de material en OpenGL | Medido: `GraphRuntime::GetOrCreateShader` en `Lunex/src/Assets/Materials/MaterialGraphCompiler.cpp` crea uno por material, aunque ya calcula la huella del código | **Alto**, solo OpenGL |
| Compilar los shaders antes de jugar | Ejecutado: se compilan al verse por primera vez | Alto en OpenGL |
| Ordenar de delante a atrás, o una pasada previa de profundidad | Código: se ordena por material | Medio |
| Calidad regulable de niebla, sombras y luz trazada | Código y medido: los pasos de niebla y el mapa de sombras del sol son constantes | **Alto**: es lo que más ayudaría a equipos modestos |
| Escalado para tarjetas que no son RTX | Código: el único escalado es DLSS | Alto si se va a publicar |
| Grabar las órdenes de dibujo en varios hilos | Código: una sola lista | Medio, después de las instancias |
| Dibujo dirigido por la GPU | Código: la función existe en el RHI de OpenGL; el render no la usa | Bajo por ahora |

### 5.3 Calidad de imagen

| Falta | Prueba | Peso |
|---|---|---|
| Calcomanías: impactos, sangre, manchas | Código: no hay componente | **Alto** en un juego de disparos |
| Partículas simuladas en la GPU | Código: no existen | Medio |
| Sondas de reflexión | Código: no existen. En Vulkan lo suple en parte la luz trazada | Bajo |
| Agua, vegetación | Código: no hay sistema propio | Según el juego |
| Sombras con transparencia recortada en Vulkan | Código: una hoja da la sombra de todo su triángulo | Medio |
| Que la misma escena se vea igual en las dos API sin cielo | Ejecutado: 84 de brillo en Vulkan, 164 en OpenGL | Medio |
| Que un objeto no dé sombra, o solo dé sombra | Código: la malla no tiene esas casillas | Medio |

### 5.4 API de scripts

Son huecos pequeños. Juntos son los que más tiempo costaron.

| Falta | Qué hubo que hacer | Id |
|---|---|---|
| Tecla o botón recién pulsado | Guardar el estado anterior de cada tecla | G-06 |
| Crear y destruir entidades | Reservas de objetos aparcados bajo el mapa | G-07 |
| Leer cualquier componente | Solo hay funciones por tema | G-07 |
| Qué hueso tocó un rayo | Buscar el hueso más cercano | G-04 |
| Cambiar altura, gravedad y velocidad del controlador de personaje | Escribir un controlador entero | G-05 |
| Velocidad de un agente de navegación | Una copia del enemigo por cada velocidad | G-18 |
| Sacar a un personaje de la navegación | Los cadáveres siguen empujando; se rodean a propósito | G-26 |
| Barrido de cápsula que no se rinda si ya toca algo | Separarse 1,5 cm y repetir | G-21 |
| Saber si hay trazado de rayos o DLSS de verdad | Un texto de aviso en el menú | G-23 |
| Leer el perfilador | Medir solo lo propio con un reloj | G-10 |
| Que navegación, secuencias y mezclador estén listos en el arranque del script | Esperar al primer fotograma | G-24, G-28 |
| Datos propios como asset (armas, oleadas, precios) | Tablas en C++ | nuevo |
| Que `ui.Show` y `ui.Hide` actúen sobre un lienzo, o avisen | Un panel raíz dentro de cada lienzo | G-17 |

### 5.5 Física y animación

| Falta | Prueba | Peso |
|---|---|---|
| Que las cajas de impacto no se comprueben entre sí | Medido: hasta 38 ms de física con 100 personajes juntos. Se evita con las capas del proyecto (G-32) | **Alto** con multitudes |
| Física en varios hilos | Código: el mundo de Bullet es de un hilo | Medio: con 100 personajes la física vuelve a ser lo más caro de la CPU |
| Más de 256 agentes a la vez | Código: `NavigationSystem.cpp` lo fija | Bajo |
| Animar personajes en varios hilos | Código: el sistema de animación no reparte trabajo; 3,5 ms con 100 personajes | Medio con 100 |
| Animar menos a menudo a los que están lejos | Código: no existe | Medio con 100 |
| Cinemática inversa estable con peso parcial u objetivo lejano | Ejecutado: la mano temblaba hasta 25 cm | Medio |
| Capas, consultas y contactos en 2D para scripts | Código | Alto en un juego 2D |

### 5.6 Editor

| Falta | Prueba | Peso |
|---|---|---|
| Preguntar antes de perder cambios al abrir, crear o salir | Código | **Alto**: se pierde trabajo |
| Borrar assets a la papelera | Código: se borran del todo y sin preguntar | **Alto** |
| Elegir la escena inicial del proyecto | Código: no hay control | Medio |
| Copiar y pegar entidades | Código | Medio |
| Volver a abrir la línea de tiempo tras cerrarla | Código | Medio |
| Cambios de un prefab aplicados o descartados por copia | Hecho (copias enlazadas, `Asset/PrefabLinks`); sin prefabs anidados ni editor de prefabs | Medio |
| Recargar un script sin parar la partida | Hecho (ver la tabla de lo hecho) | Medio |
| Volver a compilar un script cuando cambia una cabecera suya | Ejecutado: hay que tocar el fichero principal | Medio |
| Un aviso de coste: triángulos, materiales y luces de la escena | Ejecutado: hubo modelos de 100 000 triángulos sin que nada avisara | Medio |

### 5.7 Plataformas y publicación

| Falta | Prueba | Peso |
|---|---|---|
| Probar Vulkan en Linux | Código: compila en CI; nunca se ha ejecutado | Medio |
| Probar en AMD e Intel | Un portátil con RTX 4070 es el único equipo usado | **Alto** antes de publicar |
| Exportar para otro sistema | Código | Bajo |
| Probar un mando físico | Nunca se ha hecho | Alto antes de publicar |
| Probar la red entre dos equipos reales | Nunca se ha hecho | Alto si hay multijugador |
| Informe de cierres enviado por el jugador | Código: el volcado se queda en su equipo | Medio |
| Instalador, iconos por tamaño y firma del ejecutable | No comprobado; el motor entrega una carpeta | Medio |

---

## 6. Cómo es desarrollar con Lunex

### Lo que funciona muy bien

- **Los formatos son texto.** Escenas, materiales, grafos, sonidos y secuencias se leen, se comparan y se generan. Las 53 escenas del juego se vuelven a escribir en 24 segundos. Es la mayor ventaja práctica del motor y no conviene perderla.
- **Una escena de prueba por sistema.** Arrancar el runtime en cualquier escena, con número de fotogramas y captura, permitió 18 escenas con más de 250 comprobaciones que se ejecutan solas.
- **El ejecutable es el mismo programa.** Lo que pasa en el runtime pasa en el juego exportado.
- **Las dos API conviven.** El juego entero corre en Vulkan y en OpenGL sin tocar un script.
- **La animación aguanta lo que se le pida**, incluida una puñalada donde dos cuerpos siguen el mismo punto con cinemática inversa.
- **Los mensajes de error suelen decir qué falla**, con ruta y motivo.

### Lo que cuesta

- **Los fallos callados.** Lo que más tiempo se llevó no fueron errores, sino cosas que no hacían nada sin decirlo: `ui.Hide` sobre un lienzo, un colisionador cuyo desplazamiento no se aplicaba, un agente fuera de la malla que tapona una puerta, un volumen que el mezclador borra después. **Regla que propongo: ninguna función de la API puede fracasar en silencio.**
- **El orden de arranque no está escrito.** Un script no sabe qué sistemas están listos cuando empieza.
- **Los valores de fábrica pueden salir muy caros.** Todas las capas de colisión chocan con todas. Con 100 enemigos eso costaba 20 ms por fotograma y se arregló cambiando un número del proyecto. Nada lo avisaba: hubo que medir.
- **Se mide a ciegas desde el juego.** Las herramientas de medida son buenas, pero solo viven en el editor.
- **La espera al probar.** Cada arranque de una escena grande cuesta de 8 a 10 segundos. En un día de trabajo son decenas de minutos.
- **Dos renderizadores.** No comparten pasadas ni shaders, así que cada función de imagen se escribe dos veces o falta en uno.

### El ciclo real de trabajo

1. Cambiar el script y compilar: unos segundos.
2. Arrancar la escena de prueba: de 8 a 10 segundos si usa el mapa.
3. Leer el resultado en el registro o en la captura.
4. Exportar: unos 25 segundos.

El paso 2 es el que hay que atacar.

---

## 7. Qué potenciar, qué dejar y qué quitar

### Potenciar: es lo que distingue a Lunex

| Qué | Por qué |
|---|---|
| **Animación y rigs dentro del motor** | Se hace el rig, la acción y el grafo sin salir del editor. Ya es la parte más madura |
| **Nodos en todo**: materiales, cielo y geometría con el mismo editor | Coherente y potente. Falta que Geometry Nodes use instancias de verdad al dibujar |
| **Trazado de rayos como opción de juego**, no solo de captura | Con reconstrucción de rayos y generación de fotogramas ya es jugable |
| **Todo automatizable desde la línea de comandos** | Permite probar sin personas y trabajar con agentes. Faltan órdenes para hornear, importar y validar |
| **Las secuencias** | Con poco más (mezcla de cámaras, vista previa fiel) sirven para cinemáticas largas |

### Dejar como está

| Qué | Por qué |
|---|---|
| Bullet como física | Con 25 enemigos no es el límite, y con 100 lo caro era cómo se usa. Cambiarlo cuesta mucho y hoy no compra nada |
| Las escenas en YAML | Lo que más repite la carga son modelos y materiales. El tiempo de leer el texto no se ha medido aparte: medirlo tras la fase A |
| El modelo de entidades y sistemas | Aguanta más de mil entidades sin destacar en las medidas |
| Un solo lenguaje de scripts, C++, más blueprints | Añadir C# sería un segundo motor de scripts que mantener |
| La interfaz del editor en ImGui | Suficiente. Rehacerla no arregla ningún problema de esta lista |

### No hacer todavía

- **Reescribir el render sobre un grafo de fotograma.** Es tentador y ordenaría las pasadas, pero no arregla ninguno de los cinco problemas. Tiene sentido cuando haya que añadir varias pasadas en la fase B; no antes.
- **Dibujo dirigido por la GPU y mallas virtuales.** Las instancias y los niveles de detalle darán casi todo con una parte del trabajo.
- **macOS, consolas y móviles.** No hay capa gráfica que los sostenga.
- **Mundos abiertos.** Antes hace falta cargar en segundo plano.

### Quitar o decidir

| Qué | Propuesta |
|---|---|
| **OpenGL** | La decisión más importante del informe: ver el apartado 10 |
| El RHI común, que en Vulkan solo crea texturas | O se completa o se reconoce que es la capa de OpenGL. Hoy confunde |
| `AssetRegistry`, `AssetManager` y `AssetLoader`, que se inicializan y nadie usa | Que sean la caché de la fase A, o borrarlos |
| `LNX_CORE_ASSERT`, que no se ejecuta nunca | Activarlo en Debug. Es una línea, y seguramente destape fallos |
| `vendor/mono` y lo que el README dice de C# | Borrar |
| Los documentos viejos de la raíz (la lista está en [Limitaciones conocidas](KNOWN_LIMITATIONS.md)) | Borrarlos o moverlos: contradicen al código |
| Los instaladores sueltos en `Lunex-Editor/Resources/Icons/ContentBrowser` | No son del motor ni están en git. Son tuyos: revísalos antes de borrar nada |

---

## 8. Qué añadir nuevo

Por orden de lo que da a cambio de lo que cuesta (opinión).

1. **Calcomanías.** En el render diferido son una pasada más. Cambian el aspecto de cualquier juego de acción.
2. **Preajustes de calidad del motor**: baja, media, alta y ultra, para niebla, sombras, luz trazada y distancia. Hoy cada juego tendría que inventarlos y no puede.
3. **Un escalado que funcione en cualquier tarjeta**, por ejemplo FSR de AMD. Hay que revisar su licencia y su versión para Vulkan antes de elegir.
4. **Assets de datos**: una tabla con campos que se edita en el inspector y se lee desde un script.
5. **Un panel de coste de la escena**: triángulos, llamadas, luces con sombra y memoria, con aviso al pasarse.
6. **Simplificar modelos al importar**, con varios niveles. TOLLWORKS lo hizo fuera con meshoptimizer, de licencia MIT, y salió bien.
7. **Escenas dentro de escenas**, cargadas en segundo plano.
8. **Partículas en la GPU.**
9. **Grabar y repetir una partida** a partir de las entradas. Haría reproducibles los fallos y las medidas.
10. **Una plantilla de juego en primera persona** sacada de TOLLWORKS: controlador, armas, menú y opciones.

---

## 9. Plan por fases

Cada fase acaba en algo que se nota y se comprueba. El tamaño es relativo: S, M, L o XL. El orden importa: A desbloquea el trabajo diario y las demás se apoyan en sus pruebas.

### Fase A — Que no se pare (tamaño M)

**Objetivo:** cargar deprisa, sin tirones, y saber cuándo se rompe algo.

| Tarea | Dónde | Tamaño |
|---|---|---|
| A1. Caché de modelos y materiales por identificador, compartida entre entidades. Cuidado: lo que una entidad cambia en su material no puede tocar al de las demás | `Lunex/src/Scene/Serialization/RenderComponentSerializers.cpp`, `Lunex/src/Assets` | M |
| A2. Compartir los shaders de material de OpenGL por su huella (`CodeHash`) | `Lunex/src/Assets/Materials/MaterialGraphCompiler.cpp` | S |
| A3. Compilar durante la carga los shaders de los materiales de la escena | el mismo, y la carga de escenas | S |
| A4. Activar los asserts en Debug y arreglar lo que salga | `Lunex/src/Core/Core.h` | S |
| A5. Preguntar por los cambios sin guardar; borrar a la papelera | `Lunex-Editor/src/Editor/Project`, `Lunex-Editor/src/Panels/ContentBrowser` | S |
| A6. Pruebas de guardar y abrir: cada componente, ida y vuelta | `Lunex-Tests/src/suites` | M |
| A7. Prueba de humo del render: abrir una escena, comparar la imagen con una de referencia | CI de Windows y Linux | M |

**Se acepta cuando:**
- Karnstadt se carga en menos de la mitad de lo que tarda hoy, medido cinco veces en cada API.
- Una partida automática en OpenGL no tiene fotogramas de más de 100 ms después de cargar.
- El número de lecturas de disco por modelo es uno.
- Dos entidades con el mismo material, una de ellas modificada, siguen viéndose distintas.

**Riesgo:** medio, por A1. Los materiales se modifican por entidad y hoy la copia los protege por casualidad.

### Fase B — Dibujar mucho (tamaño L)

**Objetivo:** un mapa grande sin simplificar modelos a mano, y calidad regulable.

| Tarea | Tamaño |
|---|---|
| B1. Instancias en geometría y en sombras: agrupar por malla y material. **Hecho (2026-12-25), solo en Vulkan**: 10 000 objetos repetidos, de 8233 llamadas a 10 para la cámara; CPU de dibujo de 31–42 ms a 12 ms (dos rondas alternas, 1080p, tope de 60 FPS, RTX 4070 Laptop) con la imagen idéntica. En el campanario, 207 llamadas a 135 | M |
| B2. Niveles de detalle: elegirlos por tamaño en pantalla. **Hecho (2026-12-25), solo en el raster de Vulkan**: se generan solos en segundo plano al cargar, sin guardarlos en disco, y no hay fundido entre niveles (el error admitido es de 1 píxel en High). 400 modelos originales a 1080p: de 17,6 a 1,8 millones de triángulos y de 19 a 9,7 ms de GPU (dos rondas alternas, tope de 60 FPS, RTX 4070 Laptop), lo mismo que con los modelos aligerados a mano (10,4 ms) | M |
| B3. Descartar lo tapado, con la profundidad del fotograma anterior | M |
| B4. Preajustes de calidad: pasos y resolución de niebla, mapa de sombras, luz trazada, distancia. En los ajustes del proyecto, en `Lunex.Settings` y en los perfiles de build | M |
| B5. Niebla en una rejilla 3D alineada con la vista, en lugar de recorrerla por píxel | L |
| B6. Que Geometry Nodes entregue instancias al render sin convertirlas en triángulos | S, tras B1 |
| B7. Escalado para cualquier tarjeta | M |
| B8. Panel de coste de la escena | S |

**Se acepta cuando:**
- Una escena de prueba con 10 000 objetos repetidos se dibuja con menos de 100 llamadas.
- Karnstadt con los modelos originales, sin aligerar, cuesta como mucho lo que hoy con los aligerados.
- El preajuste bajo cuesta como mucho la mitad de GPU que el alto en la plaza.
- Las imágenes con y sin cada técnica son iguales salvo en lo previsto.

**Riesgo:** alto en B3 y B5. Conviene revisarlas aparte y con las capas de validación de Vulkan.

### Fase C — Una API sin rodeos (tamaño M)

**Objetivo:** que el próximo juego no tenga que escribir ninguno de los rodeos del apartado 5.4.

| Tarea | Tamaño |
|---|---|
| C1. Tecla y botón recién pulsado y recién soltado | S |
| C2. Crear y destruir entidades; destruir también a los hijos | S |
| C3. El rayo dice el hueso | S |
| C4. Navegación: velocidad, activar, desactivar y preguntar si está en la malla | S |
| C5. Controlador de personaje con altura, velocidad y gravedad; altura que falla si no cabe | M |
| C6. Barrido de cápsula que ignora los contactos que no se oponen, y su versión con todos los impactos | S |
| C7. Orden de arranque escrito y respetado: todos los sistemas listos antes del primer arranque de un script | M |
| C8. Cinemática inversa: aplicar el peso al paso y acercar el objetivo al alcance | M |
| C9. Preguntar por el trazado de rayos y DLSS; leer el perfilador | S |
| C10. Aviso, una vez por sitio, en toda función que no pueda hacer lo pedido | M |
| C11. Assets de datos | M |
| C12. Cajas de impacto en un grupo propio: responden a rayos y no hacen pareja con nada | S |

**Se acepta cuando:** TOLLWORKS funciona igual quitando sus rodeos, con sus más de 250 comprobaciones en verde, y cada función nueva tiene prueba en el repositorio.

**Riesgo:** bajo. Es la fase con mejor relación entre trabajo y alivio después de la A.

### Fase D — Mundo continuo (tamaño L)

| Tarea | Tamaño |
|---|---|
| D1. Carga de una escena en segundo plano, con progreso. **Hecha** (cifras debajo) | L |
| D2. Escenas dentro de escenas: añadir y quitar trozos | L |
| D3. Entidades que sobreviven al cambio de escena | M |
| D4. Texturas por partes, con un límite de memoria | L |
| D5. Navegación por trozos que se unen. **A medias**: los trozos ya se calculan en los trabajadores y se cambian de uno en uno; falta unir los de escenas distintas (con D2) | M |

**Se acepta cuando:** se viaja de la ciudad al campanario sin que ningún fotograma pase de 50 ms y sin que el juego empaquete la partida a mano.

**D1, medido el 2026-12-25** (TOLLWORKS, escena de prueba con 25 enemigos y campanario, Vulkan raster, versión Release limitada a 60 FPS, i9-13900H y RTX 4070 Laptop; el fotograma del cambio y el siguiente, en ms):

| Viaje | Sin precarga | Con `PreloadScene`, 4 ejecuciones |
|---|---|---|
| De la ciudad al campanario | 856–858 y 215–257 | 34–65 y 80–84 |
| Del campanario a la ciudad | 1649–1724 y 520–582 | 45–79 y 50–72 |

La meta de 50 ms no se cumple del todo. De los 80 ms del segundo fotograma, unos 50 son la primera actualización del script del juego. Durante la precarga, en frío, el paso más largo es de 56–57 ms en las dos API (leer las entidades). La imagen del campanario con y sin precarga es la misma: idéntica en OpenGL, y dentro del ruido entre ejecuciones en Vulkan y en el trazador.

**Riesgo:** alto. Toca los hilos, la vida de los recursos y casi todos los sistemas. Necesita un diseño escrito antes, y la fase A terminada.

### Fase E — Imagen (tamaño M)

Calcomanías (S-M), casillas de sombra en la malla (S), sombras con transparencia recortada en Vulkan (S), igualar la luz sin cielo entre las dos API (S), partículas en la GPU (M) y sondas de reflexión para quien no tenga trazado de rayos (M).

**Se acepta cuando:** hay una escena de prueba por función, igual en las API que la soportan, y TOLLWORKS usa las calcomanías para impactos y sangre.

### Fase F — Editor para personas (tamaño M)

**Antes de empezar:** que alguien haga un nivel pequeño solo con el editor y apunte cada molestia. Sin eso, esta lista es una suposición.

Lo ya sabido: copiar y pegar entidades, elegir la escena inicial, prefabs con cambios por copia (hecho), recompilar cuando cambia una cabecera, recargar scripts sin parar, la línea de tiempo que no vuelve, y que duplicar un material le dé un identificador nuevo.

**Se acepta cuando:** esa persona repite el nivel y su lista de molestias graves está vacía.

### Fase G — Publicable (tamaño M)

Probar en AMD, Intel y una NVIDIA sin RTX; Linux con tarjeta real; un mando físico; dos equipos por internet; instalador; informe de cierres con permiso del jugador; versión de los guardados comprobada.

**Se acepta cuando:** una persona ajena instala el juego en su equipo, juega una hora y, si algo falla, llega el informe.

### Orden y dependencias

```
A ──> B ──> E
│
├──> C ──> F
│
└──> D (necesita A; mejor con C7 hecha)

G al final, pero probar en otra tarjeta gráfica conviene hacerlo ya, tras A
```

Si solo se hacen dos cosas, que sean **A y C**.

---

## 10. Decisiones que son tuyas

**1. ¿Se mantiene OpenGL?** Es la decisión que más trabajo ahorra o cuesta.

| Opción | A favor | En contra |
|---|---|---|
| Congelarlo: arreglar A2 y no añadirle nada más | Sigue habiendo un respaldo y un CI sin tarjeta gráfica | Las dos imágenes se alejarán |
| Mantenerlo al día | Mismo aspecto en todas partes | Cada función de las fases B y E cuesta el doble |
| Retirarlo | Un solo render | Se pierde el arranque de respaldo; hay que rehacer el RHI, la vista previa y el CI, que hoy dependen de él |

**Recomiendo congelarlo.** Es el respaldo cuando Vulkan no arranca y lo que usa el CI.

**2. ¿Para quién es Lunex?** Si es para tus juegos, el orden de arriba vale. Si es para que lo use otra gente, F y la documentación de usuario pasan delante de D y E.

**3. ¿El siguiente juego será del mismo tipo?** Un juego 2D cambia el plan: habría que terminar primero la física 2D para scripts.

---

## 11. Cómo saber si se avanza

Repetir estas medidas al cerrar cada fase, en el mismo equipo y con el mismo juego.

| Medida | Hoy | Meta | Fase |
|---|---|---|---|
| Segundos de carga de Karnstadt | de 8 a 10 | menos de 4 | A |
| Peor fotograma de la partida automática, OpenGL | 1649 ms | menos de 100 ms | A |
| Áreas con prueba automática en el repositorio | animación, interfaz, red, opciones, física y transformaciones | más escenas, assets, scripts y render | A, C |
| Llamadas de dibujo en la plaza (cámara + sombras) | 263 + 3091 | menos de 100 + 400 | B |
| GPU en la plaza, 1080p con DLSS | 14,5 ms | menos de 9 ms | B |
| Huecos abiertos en el registro del juego | 25 | menos de 8 | C |

Las metas son propuestas mías, no promesas: hay que revisarlas con la primera medida de cada fase.

---

## 12. Lo que este informe no puede asegurar

- Todo se ha medido en **un solo equipo**, con una NVIDIA RTX. Nada dice cómo va en otra tarjeta.
- Nadie ha juzgado **de oído** el sonido del motor.
- La comodidad del editor no se ha evaluado con una persona.
- El multijugador, el 2D, los blueprints y el terreno **no se usaron en este juego**: aquí no hay nada nuevo sobre ellos.
- Las causas marcadas como "Código" son lectura de la fuente. Antes de arreglar una, hay que reproducirla.
