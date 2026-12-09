precision mediump float;
varying vec2 v_texCoord;
varying vec4 v_color;
uniform sampler2D s_tex0;
// x = mul, y = add, z = 有効 (グラデーションワイプ)
uniform vec4 a_alphaMulAdd;
// この値以下の α は形に入れない
uniform float a_threshold;
void main()
{
  vec4 c = texture2D( s_tex0, v_texCoord ) * v_color;
  if( a_alphaMulAdd.z > 0.5 ) {
    c.a = clamp( c.a * a_alphaMulAdd.x + a_alphaMulAdd.y, 0.0, 1.0 );
  }
  if( c.a <= a_threshold ) discard;
  gl_FragColor = vec4( 0.0 );
}
