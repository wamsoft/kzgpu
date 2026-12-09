precision mediump float;
varying vec2 v_texCoord;
varying vec4 v_color;
uniform sampler2D s_tex0;
uniform float a_opacity;
// rgb = 色フィルタの色, a = 強さ
uniform vec4 a_filterColor;
// x = 色フィルタ (0 無し 1 ブレンド 2 加算 3 減算 4 反転 5 グレースケール)
// y = 後処理 (0 無し 1 色反転 2 rgb に a を掛ける 3 a が 0 の画素を捨てる)
// z = 頂点色の rgb の倍率
uniform vec4 a_modes;
// rgb = スクリーン色 (rgb + s - rgb * s)
uniform vec4 a_screenColor;
void main()
{
  vec4 c = texture2D( s_tex0, v_texCoord );
  int filterMode = int( a_modes.x + 0.5 );
  // グレースケールだけは頂点色を掛ける前
  if( filterMode == 5 ) {
    float v = 0.298912 * c.r + 0.586611 * c.g + 0.114478 * c.b;
    c.rgb = mix( c.rgb, vec3( v ), a_filterColor.a );
  }
  c *= v_color;
  c.rgb *= a_modes.z;
  c.rgb = c.rgb + a_screenColor.rgb - c.rgb * a_screenColor.rgb;
  c.a *= a_opacity;
  if( filterMode == 1 ) {
    c.rgb = mix( c.rgb, a_filterColor.rgb, a_filterColor.a );
  } else if( filterMode == 2 ) {
    c.rgb += a_filterColor.rgb * a_filterColor.a;
  } else if( filterMode == 3 ) {
    c.rgb -= a_filterColor.rgb * a_filterColor.a;
  } else if( filterMode == 4 ) {
    c.rgb = mix( c.rgb, vec3( 1.0 ) - c.rgb, a_filterColor.a );
  }
  int post = int( a_modes.y + 0.5 );
  if( post == 1 ) {
    c.rgb = vec3( 1.0 ) - c.rgb;
  } else if( post == 2 ) {
    c.rgb *= c.a;
  } else if( post == 3 && c.a < 0.0000001 ) {
    discard;
  }
  gl_FragColor = c;
}
