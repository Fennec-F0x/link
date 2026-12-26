namespace Runeseeker
{
    using System;
    using System.Numerics;

    public static class LargeMapProjector
    {
        private const double CameraAngle = 38.7 * Math.PI / 180.0;
        private static readonly double BaseCos = Math.Cos(CameraAngle);
        private static readonly double BaseSin = Math.Sin(CameraAngle);

        public static Vector2 GridToScreen(
            Vector2 targetGrid, Vector2 playerGrid, float deltaZ,
            Vector2 mapCenter, Vector2 mapShift, Vector2 defaultShift,
            float mapSizeY, float baseDiag, float baseResY, float zoom, RuneseekerSettings cfg)
        {
            double diag = baseDiag * mapSizeY / baseResY;
            float scale = cfg.LargeMapScaleMultiplier * zoom * 0.187812f;
            double factor = diag / (240.0 / scale);
            float cos = (float)(BaseCos * factor);
            float sin = (float)(BaseSin * factor);
            var realCenter = mapCenter + mapShift + defaultShift
                + new Vector2(0.6f + cfg.LargeMapOffsetX, 0.3f + cfg.LargeMapOffsetY);
            var delta = targetGrid - playerGrid;
            float dz = deltaZ / 10.86957f;
            return realCenter + new Vector2((delta.X - delta.Y) * cos, (dz - (delta.X + delta.Y)) * sin);
        }
    }
}
