# Demo scene credits

The optional demo pack is separate from the code license. Extract its contents at project root. Included files

evening.rgba, horizon.rgba, liberty.glb, materials.rgba, midtown-projection.rgba, midtown.depth, midtown.txt, orbit-materials.rgba, skyline.txt, streets.txt

## Liberty Island

[Statue Of Liberty Bronze Model](https://sketchfab.com/3d-models/statue-of-liberty-bronze-model-5b9aa58d51624f01b9009b52379bf18a) by jerryfisher (https://sketchfab.com/jerryfisher), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). The scene scales, moves and recolors the sculpture. Keep the model credit and license with published adaptations. The island, skyline, pedestal, water, vehicles and track are stylized.

## New York

The sunset panorama and façade sheets include generated imagery. The projection scene uses depth estimates from [Depth Anything V2 Small](https://huggingface.co/depth-anything/Depth-Anything-V2-Small-hf). These examples are approximate reconstructions and include fictional geometry.

- `materials.rgba` は生成した石・ガラス・レンガ・金属の壁面と屋上設備をまとめた2508×1254のsRGBテクスチャです。窓の反射と日照は描画時に計算します。
- 遠景用の `skyline.txt` は同じ建物データから、北緯40.715〜40.795、西経74.021〜73.949の範囲で中心部の抽出範囲外にあり、屋根の高さが105フィートを超える建物3,227件を収録しています。遠景では外周を2.2mの許容幅で簡略化しました。

- [NYC Open Data, Building Footprints](https://data.cityofnewyork.us/d/5zhs-2jue) のうち北緯40.739〜40.762、西経74.004〜73.969に収まり、屋根の高さが正の建物6,164件を使用。輪郭の外周を約0.7mの許容幅で簡略化し、屋根を三角形に分割しました。`midtown.txt` の各行はBIN、地上からの屋根の高さ（m）、頂点数、三角形数、東・南の座標（m）、屋根の頂点インデックスの順です。原点は北緯40.751、西経73.9857です。
- [NYC Open Data, NYC Street Centerline](https://data.cityofnewyork.us/d/inkn-q76z) のマンハッタンの道路を利用。`streets.txt` は始点・終点の東と南の座標、幅（m）です。幅が欠けた区間は30フィートと仮定しました。
- [Evening Road 01 (Pure Sky)](https://polyhaven.com/a/evening_road_01_puresky)（Sergej Majboroda、Jarod Guest、Poly Haven、CC0）の2K HDRI上半球を背景と反射に使用。`evening.rgba` は2048×512のRGBA8で、RGBは線形値の平方根を60倍して格納しています。
- 地面は平面です。窓、外壁、屋上設備、光源、エンパイア・ステート・ビルの上層部と尖塔は描画用に近似しました。
