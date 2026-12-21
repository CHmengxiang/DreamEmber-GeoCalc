# DreamEmber GeoCalc (梦烬几何)

> A native OpenHarmony interactive math tool: dynamic geometry, function graphs, CAS, discrete geometry, turtle graphics, spreadsheet and widgets. Fully offline.

**DreamEmber GeoCalc** is built with pure-native ArkTS plus an NAPI C++ kernel (no Web components in core features). It works entirely offline, requests no permissions and collects no data — files stay on device.

## Features

- **Dynamic geometry**: points, segments, lines, rays, circles, polygons, angles, tangents, midpoints, intersections, perpendiculars, perpendicular/angle bisectors, vectors; transformations (rotation, dilation, translation); measure length, distance, area, perimeter, slope and angle;
- **3D view**: points, lines, planes, spheres, surfaces (parametric/implicit), intersections and sections, 3D spin with perspective toggle;
- **Functions & calculus**: function graphs, slider-linked, point-by-point evaluation; derivative, integral, limits, Taylor series, ODE numerical solutions and special functions (gamma, beta, zeta, Lambert W…) computed exactly by the local CAS engine;
- **Solving & CAS**: equation/system solving, factorization, expansion, simplification, trig simplification, linear algebra (eigenvalues/eigenvectors, LU/QR/SVD, Jordan form), Gröbner bases, Laplace transforms;
- **Discrete geometry**: convex hull, Voronoi diagram, Delaunay triangulation, minimum spanning tree, traveling salesman, triangle centers (incenter/centroid/circumcenter/orthocenter…), shortest path, region sections, rigid polygons;
- **Turtle graphics**: create turtle, forward, back, turn left/right, pen up/down, color-segmented trails with a turtle marker;
- **Spreadsheet & cells**: cell values, ranges, column/row fill, column names, linked with the data view;
- **Widgets**: buttons, checkboxes (control object visibility), input boxes (bound object values);
- **Financial functions**: future value, present value, payment, rate (Excel conventions);
- **Algebra view**: all objects listed with inline rename / revalue / redefine, live-linked to the canvas; built-in math symbol keyboard with LaTeX typesetting and incremental command completion;
- **Dual layout**: single-hand portrait on phones; three-pane docked layout on tablets / 2-in-1; **2-in-1 / PC devices launch maximized (not fullscreen)**, keeping the taskbar visible;
- **Dark / light mode** follows the system;
- **Fully offline**: no ads, no account, no network, no data collection.

## Requirements

- OpenHarmony 6.1+ (API 23)
- Device types: `phone`, `tablet` and `2in1`

## Build from source

1. Clone the repo, then open the project root in **DevEco Studio**.
2. Configure signing via `File > Project Structure > Signing Configs` — **no signing material is included** in the repository (`signingConfigs` is empty).
3. Build via `Build > Build Hap(s)/APP(s)`, or CLI:

   ```bash
   node "C:\Program Files\Huawei\DevEco Studio\tools\hvigor\bin\hvigorw.js" \
     --mode module -p module=dreamEmberGeoCalc@default -p product=default \
     -p buildMode=release assembleHap --no-daemon
   ```

The C++ kernel and the statically linked **giac** CAS source are compiled automatically by hvigor via CMake (first build takes a while).

## License

Released under **GPL-3.0-or-later** (see [LICENSE](LICENSE)). Third-party components used (full notices in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)):

- **giac** (© Bernard Parisse / Institut Fourier, GPL-3.0-or-later) — the CAS statically linked into the kernel, source shipped in `entry/src/main/cpp/giac/`; accordingly the whole project is distributed under GNU GPL-3.0-or-later;
- **[RaTeX](https://github.com/erweixin/RaTeX)** (© erweixin, MIT) — KaTeX-compatible pure-Rust LaTeX math layout engine, shipped prebuilt as `libratex_ffi.so`;
- **KaTeX math fonts** (© The KaTeX Authors, SIL Open Font License 1.1) — 20 TTFs shipped as rawfile assets (`OFL.txt` included).

## Disclaimer

An independent open-source project, **not affiliated with GeoGebra GmbH**; no GeoGebra trademarks, graphic assets or source code are used (its published source and interaction design were referenced during development).

## Author

**CH梦想** (CH_mengxiang) · [Gitee](https://gitee.com/CH_mengxiang)
