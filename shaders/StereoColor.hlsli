float3 modelRgb(float3 v, uint transfer) {
    if (transfer == 2) { // HDR10, PQ BT.2020 -> linear BT.709 relative to SDR white.
        float3 p = pow(saturate(v), 1.0 / 78.84375);
        v = 10000.0 / 203.0 * pow(max(p - 0.8359375, 0) / max(18.8515625 - 18.6875 * p, 1e-6), 1.0 / 0.1593017578125);
        v = mul(float3x3(1.6605,-0.5876,-0.0728, -0.1246,1.1329,-0.0083, -0.0182,-0.1006,1.1187),v);
    } else if (transfer == 1) v *= 80.0 / 203.0; // scRGB
    else return saturate(v);
    v = max(v, 0);
    return pow(v / (1 + v), 1.0 / 2.2);
}
