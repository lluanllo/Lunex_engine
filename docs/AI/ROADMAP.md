# Programa de desarrollo: lo que viene

Escrito el 2026-12-25, a partir de lo que pidió quien desarrolla Lunex y de un inventario del código. `docs/AI/ENGINE_REPORT.md` cuenta lo que se aprendió con TOLLWORKS y define las fases A–G; este documento ordena lo que va después. Una fase se cierra cuando cumple su "se acepta cuando", no cuando existe el botón.

Estados: **hecho**, **en curso**, **pendiente**.

## Orden

| Fase | Qué | Depende de | Estado |
|---|---|---|---|
| B1–B3 | Instancias (hecho), niveles de detalle (hecho), descartar lo tapado | | en curso |
| H | Luz: el ojo que se adapta (hecho en Vulkan), nubes volumétricas (primera parte hecha), cielo físico con día, noche, luna y estrellas (hecho en Vulkan), profundidad invertida y un raster más real | | en curso |
| I | Curvas en la escena, rutas de personajes | | hecho |
| J | Audio: otra forma de trabajar | I (sonidos a lo largo de una curva) | hecho: formas de onda, alcance arrastrable, oír sin Play, lista de voces, pasos por superficie, zonas de ambiente, paredes por material, parámetros sin código, grafo de sonido y atenuación compartida |
| K | Interfaz del editor, launcher y pantallas de carga | D1 | en curso (hechos el buscador general con Ctrl+Espacio, los menús, la consola, los menús de crear, las pantallas de carga del editor y de los juegos, las pasadas de GPU en Stats, la ventana de importar modelos y el launcher con Git, plantillas y plugins) |
| L | Partículas nuevas, en la GPU | B1 | en curso (hechas las de GPU, los efectos con nodos, sombra del humo, luces, choques con toda la escena y modelos) |
| M | Destrucción y cuerpos blandos | B1 | hecho |
| N | Fuego, humo y explosiones en un dominio; fluidos como mallas | I, L | hecho en lo principal: fuego, explosiones, lagos, ríos y chorros |
| O | Shaders propios, también para la iluminación | | hecho |
| P | Simulate con el que se puede tocar todo; viento, fuerzas y uniones para toda la física | M, N | en curso: hecho el Simulate interactivo |
| Q | Nieve y arena en tiempo real | P | hecho |
| R | Geometría virtual (como Nanite), también para los rayos | B2 | hecho |
| S | Trazado de rayos en tiempo real, hasta poder jugar TOLLWORKS con él | R | en curso |
| T | TOLLWORKS otra vez, hecho desde el editor: arte, mapa, armas, física nueva y todo el audio | P–S | hecho |
| U | Naturaleza procedural: un panel propio para plantas, flores, rocas, acantilados y cristales | I, R | hecho: panel, 53 recetas con fotografías, materiales, niveles, vóxeles, viento, nodo de geometría y colisión |
| V | Peluquería: panel Hair Studio, `.luhair` y otra física del pelo | U | en curso |
| W | Gases con nodos, al nivel de EmberGen | N | pendiente, diseñado |
| X | Líquidos libres con nodos | W | pendiente, diseñado |
| Y | Naturaleza, segunda vuelta: encinas, líquenes, corteza y hojas de cerca | U | pendiente, diseñado |

La fase K se reparte: en cada fase se rehacen los paneles que toca, y lo general (tema, launcher, carga) va en la suya.

## H. Luz

- **Adaptación del ojo. Hecho (2026-12-25) en Vulkan, raster y trazador**: histograma de luminancia por fotograma, exposición con límites y velocidad distinta hacia la luz y hacia la oscuridad (`Lunex/src/Renderer/PostProcess/EyeAdaptation.h`). Cuesta 0,02 ms de GPU a 1080p (RTX 4070 Laptop). Falta: OpenGL, y ajustarla por escena y por zonas (hoy es del proyecto, y los scripts pueden cambiarla). Desde el 2026-12-27 también en OpenGL y por zona: las zonas de imagen (`Lunex/src/Scene/Components/PostProcessZoneComponent.h`) cambian exposición, color y efectos donde entra la cámara, y hay corrección de color (`Lunex/src/Renderer/PostProcess/ColorGrade.h`).
- **Nubes volumétricas, primera parte hecha (2026-12-25) en Vulkan**: capa curva que se atraviesa volando, tipos, viento, dispersión múltiple aproximada, cirros, sombra en suelo y niebla; 0,7-0,9 ms a 1080p en High (RTX 4070 Laptop). Son un nodo del World. Falta: reflejos y luz ambiental, su sombra en el trazador y OpenGL (relámpagos y mapa del tiempo pintado, hechos el 2026-12-27). Objetivo completo, al nivel de las de Unreal o DCS: una capa con altura y curvatura real, por la que se puede volar y mirar desde abajo, desde dentro y desde arriba.
- **Hecho (2026-12-27).** Las nubes se ven en espejos, metales y suelos, cuentan en la luz ambiente y en las sondas, y el trazador las refleja y recibe su sombra. **Reflejos trazados** en el raster: lo que queda detrás de la cámara o tapado, borroso según la rugosidad, por 2,0-2,8 ms a 1080p nativo (1,0-1,4 ms con DLSS Quality; RTX 4070 Laptop). Las sondas de luz empiezan por las que se ven.
  - Forma por tipos (cúmulos, estratos, cumulonimbos, cirros altos) con un mapa de tiempo que se pinta o se genera, y viento que las mueve y las transforma.
  - Luz con varias dispersiones, borde plateado a contraluz y base oscura; color del sol y del cielo según la hora; relámpagos por dentro.
  - Sombra de las nubes sobre el terreno, la niebla y los volúmenes; rayos de sol entre ellas; reflejadas en el agua y en el entorno.
  - Atmósfera física detrás, con la que se funden a lo lejos. El trazador las ve igual.
  - Dibujadas a menor resolución con acumulación entre fotogramas, sin estelas al girar la cámara ni en los objetos que pasan por delante.
- Sombras con recorte de alfa en Vulkan, calcomanías, sondas de reflejo, y la misma luz sin cielo en las dos API (lo que era la fase E).

**Se acepta cuando:** al salir de un interior oscuro la imagen deslumbra y se asienta en el tiempo configurado; en una vista quieta la exposición no oscila; cuesta menos de 0,2 ms de GPU a 1080p. Las nubes cuestan menos de 2,5 ms a 1080p en calidad alta en la RTX 4070 Laptop, se atraviesan volando sin saltos ni ruido visible, y aguantan la comparación, puesta de sol incluida, con capturas de Unreal y DCS vistas en las mismas condiciones.

## I. Curvas y rutas

Lo que hay: `Geometry::Curves` solo vive dentro de un grafo de geometría; `BT.Patrol` recorre los hijos de una entidad; los árboles ya tienen interrupciones por prioridad (`Lunex/src/AI/BehaviorTree.h`).

- Componente de curva (Bézier y Catmull-Rom, abierta o cerrada) que se edita en la vista: añadir, mover y partir puntos, tangentes, ajustar al suelo.
- La leen los scripts, los blueprints, las cinemáticas y los nodos de geometría.
- Rutas: paradas con espera, animación y evento en puntos de la curva; velocidad por tramos; ida y vuelta, bucle o una vez; varios personajes repartidos por la misma.
- **La interacción manda sobre la ruta**: al interactuar, el personaje se detiene, atiende, y vuelve al punto más cercano de su ruta. Sin programar nada, con un comportamiento ya hecho que se puede abrir y cambiar.

**Se acepta cuando:** desde una escena vacía, sin escribir código, un personaje recorre una curva, se para a hablar al interactuar y retoma la ruta.

**Hecho (parte de ejecución):** componentes Curve y Route (editables en el inspector, línea en la vista al seleccionar), paradas con espera, animación, evento y velocidad, los tres modos, reparto con Start, interacción que manda sobre la ruta, servicio `route` en scripts y nodos Pause / Resume / Get Route State.

**Hecho después:** los puntos se arrastran en la vista, pegados a lo que hay debajo (`Lunex-Editor/src/Viewport/CurveTool.h`), y los nodos de geometría leen curvas de la escena.

**Hecho (2026-12-27):** nodo Follow Route y patrulla por los puntos de una curva; modo Held (cámara en un raíl, tren, ascensor) con su pasador en la vista y su pista en el Sequencer; curvas leídas desde scripts y blueprints; las partidas guardadas siguen donde estaban.

## J. Audio

Lo que hay es completo por debajo: mezclador con efectos, instantáneas, música por capas, parámetros de juego. Lo que no hay: un grafo de sonido, curvas de atenuación dibujadas, ni una forma cómoda de probarlo.

- Grafo de sonido en el editor de nodos común: elegir al azar, en orden, mezclar, retrasar, modular con un parámetro, capas por distancia.
- Atenuación como curva dibujada, visible en la escena; asset compartido entre sonidos.
- Escuchar sin entrar en Play, con la posición de la cámara; arrastrar un audio a la escena crea la fuente.
- Zonas de ambiente y oclusión por materiales. Panel que dice qué suena, por qué bus y qué se ha descartado.

**Se acepta cuando:** un paso con variaciones por superficie, un ambiente por zonas y una música que sube con el combate se montan sin código y se oyen desde el editor.

## K. Interfaz, launcher y carga

Lo que hay: tema con tokens (`Lunex-Editor/src/UI/UICore.h`, `UI/Lunexi/Theme.cpp`), pero 708 colores escritos a mano en 97 archivos. El launcher crea desde plantillas (`Lunex-Editor/src/Editor/Project/ProjectTemplates.h`), clona, y muestra el estado de Git de cada proyecto; un plugin viaja en un archivo `.lxplugin` (`Lunex/src/Plugins/PluginPackage.h`). Hay pantallas de carga en el editor (`Lunex-Editor/src/Editor/Loading/EditorLoading.h`) y en los juegos (`Lunex/src/Scene/SceneChange.h`, Settings > Project). La ventana de importar modelos tiene vista previa 3D, varios archivos y lectura en segundo plano (`Lunex-Editor/src/Panels/MeshImportModal.h`), animaciones que se reproducen y el modelo como se verá de lejos (`Lunex-Editor/src/Panels/ModelPreview.h`).

- **Un solo lenguaje visual**: el de hoy, más cerca de Unreal en densidad, jerarquía y estados. Los colores a mano pasan a tokens (quedan 329 `IM_COL32(`, casi todos con significado propio: ejes, tipos de pista, dibujos sobre la escena). Se revisan todos los paneles y menús, uno a uno, con capturas de antes y después. Hecho: distribuciones de ventanas (`Lunex-Editor/src/Editor/Layout/EditorLayouts.h`), cada panel se abre en su sitio, y rehechos multijugador, historial, coste de la escena, trabajos, plugins, exportar, mezclador y la paleta del editor de interfaz.
- **Pantallas de carga** al abrir un proyecto y al cambiar de escena, con lo que está pasando de verdad (shaders, modelos, texturas, scripts) y su progreso. En el editor y en los juegos.
- **Launcher** (hecho): crear, clonar, traer y enviar con Git, ver cambios; plantillas; tipo de proyecto **Plugin**, que se empaqueta en un archivo que otro proyecto importa.
- **Importar modelos y crear `.lumesh`** (hecho): vista previa, escala y ejes, materiales, colisión, niveles de detalle, animaciones y avisos antes de importar.

**Se acepta cuando:** ningún panel usa colores fuera del tema salvo los que lo justifiquen; abrir un proyecto nunca muestra la ventana congelada; un plugin hecho en un proyecto se instala en otro sin copiar carpetas a mano.

## L. Partículas

Lo que hay: simulación en CPU, con cuerpos rígidos o en GPU (`Lunex/src/Scene/Components/ParticleComponents.h`), con módulos fijos y efectos de partida (`ParticlePresets`).

- Hecho: simulación en compute con colisión con la profundidad (200 000 partículas: 0,6 ms de GPU a 1080p), remolinos, luz y sombra recibidas, bordes blandos, orden por profundidad, hojas de fotogramas con mezcla, chispas estiradas. Efectos con varios emisores hechos con nodos de geometría (nacen de mallas, curvas y puntos; atractores, remolinos, curvas y colores por vida) y estelas.
- Hecho (2026-12-26): el humo da sombra, las partículas alumbran, chocan con toda la escena (rayos) y pueden ser modelos con su material y su sombra.
- Queda: lo de abajo que no está en las líneas anteriores.

- Simulación en compute para cientos de miles; CPU para lo que el juego necesita leer.
- Efectos como asset, con varios emisores, hechos en el editor de nodos común y con los mismos nodos que la geometría: nacer de una malla o de una curva, campos, colisión con la profundidad y con el mundo.
- Dibujo: partículas blandas, hojas de fotogramas con mezcla, estelas, mallas, luces, iluminadas y con sombra.

**Se acepta cuando:** 200 000 partículas con colisión cuestan menos de 2 ms de GPU en la RTX 4070 Laptop, y los efectos de TOLLWORKS se rehacen mejor con ellas.

## M. Destrucción y cuerpos blandos

- Fractura por celdas de Voronoi al importar o con un nodo de geometría, con cara interior y material propios.
- Trozos unidos por enlaces que se rompen por fuerza y por falta de apoyo; por capas; los trozos lejanos o quietos se retiran. Dibujados como instancias.
- Cuerpos blandos: volumen y presión, unidos a cuerpos rígidos o a huesos, con el dibujo pegado a una malla de simulación más simple.

**Se acepta cuando:** un muro de 500 trozos se rompe donde recibe el golpe sin pasar de 4 ms de física, y lo que pierde apoyo se cae.

## N. Fuego, explosiones y fluidos

- Dominio en rejilla en la GPU: velocidad, densidad, temperatura y combustible, con obstáculos de la escena. Se dibuja con los volúmenes que ya existen, en raster y en el trazador, y da luz.
- Explosión como un único asset: dominio, onda, chispas, escombros (M), sonido (J) y empuje.
- **Fluidos como mallas, no como partículas**: ríos sobre curvas con corriente, superficies de altura con ondas que responden a los cuerpos, flotación, orillas y espuma; chorros y derrames como mallas a lo largo de curvas.
- Fuentes, obstáculos y campos, también como nodos de geometría.

**Hecho (2026-12-26):** el dominio con sus emisores y partículas, y la explosión en una habitación con columnas a 1080p (10,8 ms de GPU el frame entero, RTX 4070 de portátil). Después: sombra del humo, empuje a los cuerpos y control desde scripts y blueprints. Sonido del fuego y de las explosiones, hecho por el motor (2026-12-27). Falta: el trazador.

**Hecho (2026-12-26), agua:** lagos, ríos sobre curvas y chorros, con corriente, ondas, espuma, flotación, personajes que nadan y cauce excavado en el terreno; en Vulkan y OpenGL. El río de la escena WaterDemo arrastra cajas y troncos desde su nacimiento hasta el lago. **2026-12-27:** derrames que siguen una curva con su grifo, vista partida en la línea del agua, cáusticas y sonido propio. Falta: fuentes y obstáculos como nodos de geometría.

**Se acepta cuando:** una explosión en una habitación rodea las columnas a 60 FPS, y un río sobre una curva arrastra cajas y se deforma con ellas.

## O. Shaders propios

- Asset de shader escrito en Lunex: superficie, postproceso y **modelo de iluminación**, con sus parámetros en el inspector.
- Editor con resaltado, errores en su línea y recarga al guardar. Los errores conservan la última versión buena.
- El mismo archivo en Vulkan y OpenGL; lo que el trazador no pueda seguir se dice, no se imita.

**Se acepta cuando:** un estilo de dibujo animado (luz por escalones, borde y tramado) se hace sin tocar el código del motor y se ve igual en las dos API.

**Hecho (2026-12-26):** archivos `.lushader` de luz, de efectos y de superficie, con editor dentro de Lunex, vista en vivo, errores en su línea y valores en el inspector; estilos listos en + Create > Look; control desde scripts y blueprints; juego exportado comprobado. El trazador usa superficies y efectos, no la luz propia. Además, las sombras respetan los agujeros del material. **2026-12-27:** el agua, el humo, el fuego y las partículas de la GPU también siguen el estilo (funciones `water` y `smoke`), y las sombras con agujeros llegan a OpenGL. Queda: la niebla, las nubes y las partículas de la CPU.

## P. Tocar, empujar y unir

- En Simulate se coge, se levanta, se lanza, se golpea y se hace estallar cualquier cosa con física; lo que se mueve remueve el humo. **Hecho (2026-12-26).**
- **Hecho (2026-12-26).** Campos de viento y de fuerza (dirección, punto, vórtice, turbulencia, arrastre, explosión) con forma y alcance que se arrastran en la vista. Un mismo campo mueve cuerpos, telas, cuerpos blandos, trozos, partículas, gas y agua.
- **Hecho (2026-12-26).** Uniones entre objetos (bisagra, bola, muelle, cuerda, corredera, fija) que se crean eligiendo dos objetos, con límites y motor a la vista, y que se rompen con la fuerza que se diga.

**Se acepta cuando:** un ventilador colocado en la escena mueve a la vez una bandera, unas cajas, chispas y humo, y una puerta con bisagra se arranca de un golpe, sin escribir código.

## Q. Nieve y arena

- Superficie que se hunde, se acumula y conserva huellas, con el material que toque; arena que forma montones con su ángulo de reposo; nieve que cae y cuaja. Granos sueltos solo donde se ven.
- Se dice con números hasta dónde llega en tiempo real.

**Hecho (2026-12-26):** componente Loose Ground (nieve, arena, ceniza, barro, grava), en capa o en montón, que se posa sobre el terreno, los escalones y los tejados; huellas, surcos, cráteres, nevada y deshielo; en Vulkan, OpenGL, el trazador y el juego exportado. Los números están en KNOWN_LIMITATIONS. **2026-12-27:** el viento la arrastra y la amontona detrás de lo que encuentra. Falta: que baje su coste de dibujo en superficies grandes (con la fase R).

**Se acepta cuando:** un personaje y una caja dejan huella en la nieve, y un montón de arena se derrumba al quitarle el apoyo, con su coste medido.

## R. Geometría virtual

- Mallas partidas en grupos de triángulos con una jerarquía de detalle continua, sin saltos ni grietas; elección por error en pantalla y descarte de lo tapado, en la GPU.
- Los rayos usan esa misma jerarquía: la estructura de aceleración se arma con el nivel elegido.
- Es automática desde 4096 triángulos, sin nada que activar al importar, con una vista para ver los grupos.

**Hecho (2026-12-26), raster:** 144 rocas que suman unos 300 millones de triángulos, de 23,2 ms a 8,6; el mismo campo con 2 millones, 6,3 ms. Con rayos cada objeto usa el nivel que se nota: de 17,3 ms a 15,7 (12,7 con 2 millones), y de 10,6 a 9,0 con la cámara en marcha. Los grupos dentro de la estructura de rayos se dejan: costaría montarlos cada fotograma, solo en NVIDIA, por una parte de 3 ms. Falta: leer de disco solo lo que se ve.

**Se acepta cuando:** una escena de decenas de millones de triángulos cuesta casi lo mismo que una de un millón, en raster y con rayos, sin cambios visibles al acercarse.

## S. Trazado de rayos en tiempo real

- Medir TOLLWORKS por pasadas y atacar la más cara cada vez; comparar siempre la imagen además del tiempo.

**Se acepta cuando:** una partida de TOLLWORKS mantiene 60 imágenes por segundo a 1080p en la RTX 4070 Laptop con trazado de rayos y DLSS, medido en rondas altas.

**Medido (2026-12-26), partida de prueba con 50 enemigos vivos, cuadro entero, 1080p, sin generación de imágenes:** DLSS Quality 19,3 ms, Balanced 15,9 ms (62 imágenes por segundo), Performance 13,4 ms. El humo de los volúmenes locales pasó de unos 83 ms a unos 15 en la plaza, porque ya no usa el camino general. Hay que volver a medirlo cuando la fase T cargue más el mapa.

**Con el mapa rehecho (2026-12-26):** la memoria de vídeo se llenaba y la ronda 50 no llegaba a jugarse. Con las texturas que ceden tamaño (`TextureStreaming`) termina: DLSS Quality, 1080p, 23,1 ms de media (p99 27,5) y 6,9 GB. Falta volver a bajar de 16,7 ms.

**Después (2026-12-27, una medición por modo):** DLSS Performance 15,5 ms de media (p99 20,9), Balanced 18,9 (p99 22,4). El límite era la CPU, unos 19 ms por cuadro en el editor, y no la tarjeta. Ahora son unos 13: las listas de luces ya no se rehacen cada vez que una lámpara parpadea o se mueve un poco, y las telas lejanas dan menos pasos. En la GPU, los personajes lejanos y los fuegos pequeños se actualizan en cuadros alternos. En Balanced el límite es la GPU: 8,6 ms de trazado y 3 de reconstrucción de DLSS.

**Retroceso encontrado y corregido (2026-12-27):** el seno escrito a mano de `lnx_hash33` (`noise.glsl`) costaba unos 3 ms por cuadro en la partida de 50 enemigos, porque los materiales con ruido lo evalúan decenas de veces en cada impacto. Ahora usa el `sin()` de la tarjeta con el ángulo `precise`. Además, los volúmenes locales solo se vuelven a calcular cuando cambian, y la cúpula de nubes reparte su trabajo entre dos cuadros. Dos mediciones por modo, 1080p, sin generación de imágenes: Balanced 18,7-18,9 ms de media (p99 24), Performance 15,9-16,0 (p99 21). En cuatro vistas fijas de Karnstadt con DLSS Quality, el trazado completo baja de 19,4-24,1 ms a 17,6-19,8. Falta bajar Balanced de 16,7 ms.

**Vértice compacto (hecho, 2026-12-27):** el vértice de la GPU de Vulkan ocupa 52 bytes en vez de 84 (`GpuVertex` en `Lunex/src/Renderer/Vulkan/GpuVertex.h`, y su lectura en `Lunex-Editor/assets/shaders/vulkan/shared/vertex.glsl`): normal en 16 bits, tangentes en 10 bits y color en media precisión. En el mapa Belfry de TOLLWORKS, con las mallas que carga el editor sin Play, la geometría baja de 519 a 376 MB (path tracer) y de 522 a 366-378 MB (raster); el tiempo por fotograma no cambia más que el ruido. OpenGL y la malla de la CPU siguen con 84.

## T. TOLLWORKS otra vez

- Se hace **desde el editor**, y cada tropiezo del flujo de trabajo se apunta en `ENGINE_GAPS.md` y se arregla en Lunex.
- Mapa, modelos y texturas nuevos; más armas; el cielo nuevo; telas, charcos con agua de verdad, chispas e impactos por material, paredes que se rompen con explosivos, humo y fuego volumétricos.
- Todo el audio: voces de los personajes, zombis, armas, máquinas, ambiente y música.

**Se acepta cuando:** se juega una partida entera en la versión exportada con todo lo anterior y cada recurso tiene su origen y licencia apuntados.

## U. Naturaleza procedural: plantas, rocas y cristales

Pedido el 2026-12-27: crear dentro de Lunex cualquier planta y lo que deja en el suelo, sin salir a otro programa.

- **Un panel solo para esto**, con vista propia: se parte de una especie o de cero, se mueven sus valores y la planta cambia al momento. Lo importante se arrastra en la vista (altura, copa, inclinación, dónde empiezan las ramas).
- **De todo**: hierba, helechos, flores, arbustos, trepadoras; árboles de todo tipo hasta una secuoya; ramas sueltas, troncos caídos, tocones, raíces a la vista. Con corteza de verdad: grietas, placas, corteza que se suelta, musgo, hongos, cortes y nudos.
- **Rocas** (ampliado el mismo día): cantos, piedras rotas, bloques, paredes de acantilado, estratos, columnas de basalto, grava. **Cristales y minerales**: racimos de cuarzo, geodas, vetas que brillan dentro de la roca con cristales que salen de ellas.
- **De otro mundo**: bulbos, tentáculos, espirales, membranas, vainas y venas, puntas o manchas con luz propia.
- **Materiales propios**: corteza, hoja, pétalo, roca, cristal y veta, hechos con nodos y con sus colores en el mismo panel.
- **Por niveles** (tronco, ramas, ramitas, hojas), cada uno con su reparto, su ángulo, su curva y su grosor; la planta busca la luz, cede a su peso y rodea lo que tiene al lado. Cada semilla da un ejemplar distinto de la misma especie.
- **Es un asset** y también nodos de geometría: el panel y los nodos usan el mismo generador, y el resultado se puede seguir trabajando con el resto de nodos.
- **Se usa como lo demás**: el pincel de dispersión, las instancias, los niveles de detalle (con una imagen de lejos), el viento de los Force Field, la colisión del tronco, la destrucción, scripts, blueprints y el juego exportado.

**Se acepta cuando:** en el panel se hacen, sin tocar código ni importar nada, una brizna de hierba, un helecho, una flor, un roble, una secuoya, un tronco caído con la corteza suelta, una roca, una pared de acantilado, un racimo de cuarzo, una veta que brilla y una planta alienígena; se pinta un bosque con ellos y se mueve con el viento, con su coste medido en Vulkan y visto en OpenGL y en el trazador.

**2026-12-28:** el desarrollo queda en pausa a petición de quien desarrolla Lunex, mientras lo prueba todo.

## V. Peluquería: panel, `.luhair` y física del pelo

Pedido el 2027-01-02: un panel para hacer peinados sobre un modelo o una esfera, con coletas, rastas y lo que haga falta, guardarlos y usarlos en otros modelos; decir qué se mueve y qué no (gomina, degradados); y una física que no parezca sacar energía de la nada, que siga los movimientos y que se comporte como un grupo.

**Física** (`Nature/HairChains`), en la CPU, con pasos cortos:

- La cabeza lleva consigo parte del pelo (`Follow`): se mueven a la vez la posición de ahora y la anterior, así que no nace velocidad. Lo demás es inercia.
- La velocidad sale una sola vez, después de todas las correcciones, y se le quita lo que la corrección de longitud le dio (Müller, "Fast Simulation of Inextensible Hair and Fur"). Los choques quitan lo que va hacia dentro y rozan; no rebotan.
- **Grupo:** una rejilla con la densidad y la velocidad de los mechones. Cada uno tiende a la velocidad de los de su lado y se aparta solo si hay más densidad que en reposo.
- **Cuerpo:** cápsulas de los huesos de quien lo lleva.
- **Qué se mueve:** `Hold` de 0 a 1 por punto = grupo de vértices x curva de raíz a punta x gomina pintada. Con 1 va rígido con la cabeza.
- Se prueba con números: sin viento ni movimiento la energía nunca sube.

**Peinado** (`.luhair`): superficie de origen (modelo o esfera), estilo, guías (raíz, dirección por tramos, largo, cantidad, gomina), recogidos y material. Los recogidos no tocan las guías, se aplican encima y se pueden quitar: **coleta, trenza, rasta y moño**, cada uno con su punto de atado, su curva, su grosor y las guías que recoge. Las rastas también se hacen de toda la cabeza (mechones por zona).

**Pasar a otro modelo:** se ajusta por el tamaño y el sitio de la zona con pelo, cada raíz va al punto más cercano de la piel nueva y gira con ella; encima hay mover, girar y escalar.

**Panel Hair Studio:** vista propia con cielo y cámara, modelo o esfera, pinceles (añadir, quitar, peinar, agarrar, alargar, cortar, suavizar, ahuecar, aplanar, gomina), simetría, recogidos, prueba de movimiento (girar, sacudir, viento) y biblioteca de peinados.

**Grupos de vértices:** el menú de modo ofrece pintar en cualquier malla, y el campo Density del pelo crea, pinta y usa el grupo sin salir de él.

**Se acepta cuando:** en el panel se hacen una melena, una coleta, una trenza, rastas y un corte con gomina; se guardan, se ponen en otro personaje y se mueven bien al andar y girar, con su coste medido.

**Estado (2027-01-02):** hecho. Sus límites están en [KNOWN_LIMITATIONS](KNOWN_LIMITATIONS.md).

## W. Simulación de gases con nodos

Pedido el 2027-01-02: fuego, humo y explosiones con un editor de nodos al nivel de EmberGen. El componente de ahora (un dominio con deslizadores) se queda corto.

**Lo que ya hay y se conserva:** el simulador de `SceneRenderer/Gas` (ladrillos activos, MacCormack, multigrid, combustión con expansión, obstáculos, campos) y el lienzo de nodos compartido (`UI/Graph/NodeGraphEditor`, `Graph/NodeGraph`).

**Decisiones**

- **Un asset `.lusim`** con un grafo. El registro de nodos es uno para gases y líquidos: comparten formas, fuerzas, obstáculos, curvas y exportación; cambia el nodo Simulation.
- **El grafo no compila shaders.** Se evalúa en la CPU en cada instante y da los datos del dominio (`GPUGasDomain`): mover un valor se ve en el siguiente cuadro. Solo las formas necesitan más: una lista corta de operaciones (esfera, caja, cápsula, toro, cilindro, cono, malla; unir, restar, cortar, mezclar, cáscara, ruido) que `source.comp` recorre.
- **Cadena:** Shape -> Emitter -> Simulation <- Force, Collider; Simulation -> Shading -> Output. Una fuerza unida a un Emitter actúa solo dentro de su forma; unida a Simulation, en todo el dominio.
- **Nodos:** formas (Primitive, Burst, Mesh, Noise, Transform, Blend, Modifier), emisores (Volume, Particles), fuerzas (Point, Line, Vortex, Noise, Wind, Vorticles), Collider, Simulation, Combustion, Dissipation, Vorticity, Shading, Light, moduladores (Curve, Oscillator, Envelope, Random, Math, Time) y Output. Cualquier número acepta un modulador: así se anima.
- **El componente** elige un `.lusim` y puede cambiar sus parámetros expuestos, como los nodos de geometría. Sin archivo sigue como hasta ahora: las escenas de antes no cambian. "Edit As Nodes" convierte un dominio y sus fuentes en un grafo.
- **El panel Simulation:** vista propia con su cámara, lienzo, detalles y línea de tiempo (reproducir, parar, reiniciar, un paso, bucle, semilla); biblioteca de efectos con imagen.
- **Mejoras del simulador**, cada una medida contra la de antes: oxígeno y extinción, vorticidad a dos escalas con máscaras, desgarro, disipación por campo, varias octavas de dispersión de la luz, resplandor de la llama en el humo y onda de choque analítica (distorsión, polvo y empuje; no se resuelve la onda compresible).
- **Exportar:** flipbook con color, vectores de movimiento, normales y luz en seis direcciones.

**Se acepta cuando:** en el panel se hace desde cero una hoguera, una explosión con onda y polvo, un misil con estela y un humo de colores, sin tocar código; se usan en una escena del sandbox en raster y path tracer, y el coste por efecto queda medido.

**Estado (2027-01-02):** hecho, menos exportar flipbooks.

## X. Líquidos libres con nodos

Hoy el agua es una altura por punto (lagos, ríos, chorros): no salpica, no llena un vaso ni rompe sobre sí misma.

- **Solver nuevo en GPU:** partículas con rejilla (APIC con mezcla FLIP), sobre la misma rejilla escalonada, ladrillos y multigrid del gas. Corrección de densidad para no perder volumen. Viscosidad implícita y tensión superficial.
- **Presupuesto:** de 200 a 500 mil partículas en vivo. Ninguna fuente publicada fiable da más a 60 fps en una tarjeta concreta, así que el límite se fija midiendo.
- **Superficie en pantalla:** profundidad de las partículas, filtro de rango estrecho, grosor, refracción y absorción con el sombreado del agua que ya existe. Espuma, salpicaduras y burbujas aparte, según el aire atrapado, la cresta y la energía.
- **Nodos:** los de W más Liquid Simulation, Drain, Appearance (color, índice, rugosidad, viscosidad) y Whitewater.
- **Con la escena:** choca con los cuerpos y los empuja, y flotan en él.
- **Explosiones en el agua (pedido el 2027-01-02, con imagen de referencia):** bola de fuego del gas, corona de chorros de agua pulverizada (niebla blanca y pesada que sube y cae), disco de espuma que se abre y ola en anillo. La onda de choque de una simulación empuja las superficies de agua de la escena (`WaterField`): cráter, ola y espuma. Efecto «Water Blast» en la biblioteca.

**Se acepta cuando:** se llena un vaso, se rompe una presa contra pilares con espuma, y cae miel, en el sandbox y con su coste medido.

**Estado (2027-01-02):** hecho, con las explosiones en el agua. Solo en Vulkan.

## Y. Naturaleza, segunda vuelta

Pedido el 2027-01-02: modelos y generación más precisos, líquenes como los de las encinas y texturas con más detalle.

- **Encina** (*Quercus rotundifolia*): de 8 a 12 m, tronco corto y grueso, copa ancha, redonda y densa; hojas de 1,2 a 6,5 x 1 a 2,5 cm, verde oscuro con brillo por arriba y fieltro gris por abajo; bellotas de 15 a 35 mm con cúpula hasta la mitad; corteza en placas pequeñas casi cuadradas. Más alcornoque y quejigo.
- **Líquenes** por forma, con datos de especies de encinar:
  - Costra (*Lecanora*, *Lecidella*): manchas de 1 a 5 cm con discos, dentro del material (color, rugosidad y relieve).
  - Hoja (*Xanthoria* naranja, *Parmelina* gris azulada, *Flavoparmelia* verde amarillenta): rosetas de lóbulos con los bordes levantados, en geometría.
  - Arbusto (*Evernia*, *Ramalina*): cintas ramificadas que cuelgan y se mueven con el viento.
  - Crecen por agregación sobre la superficie (Desbenoit, Galin y Akkouche, 2004): cada colonia compite por el sitio, con la luz y la humedad. Musgo abajo y a la sombra, hoja en el tronco medio y encima de las ramas, arbusto en las ramas altas, costra en la corteza joven.
- **Árboles:** reparto de la luz entre yemas (Palubicki y otros, 2009) con sombra en vóxeles y poda de lo que no recibe; grosores por suma de áreas; horquillas unidas sin costura; ramillas densas, algunas secas.
- **Materiales de cerca:** mosaico hexagonal sin repetición (Mikkelsen, 2022), mezcla por altura, detalle fino que se va con la distancia, máscaras de cavidad y arista, y cara y envés distintos en las hojas.
- **Rocas:** bloques cortados por familias de fracturas, estratos con dureza distinta y desgaste de las aristas.
- **Fotografías:** solo CC0. No hay atlas libre de encina ni de líquenes: los líquenes se generan y la hoja se adapta de una parecida, y así se dice.

**Se acepta cuando:** una encina con líquenes aguanta la cámara a 30 cm del tronco y a 50 m, en raster y path tracer, con su coste medido.

**Estado (2027-01-02):** hecho, menos el alcornoque y el quejigo. La hoja de la encina es la foto de una de laurel, teñida. Encina sola en escena, vista de 960 px de ancho, una medida de cada: 3,2 a 4,6 ms de GPU en raster y 4,9 a 9,7 en path tracer (RTX 4070 Laptop).
