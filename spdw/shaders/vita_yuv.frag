#version 100

precision mediump float;
uniform sampler2D m_samp0;
uniform sampler2D m_samp1;
uniform sampler2D m_samp2;
varying vec4 m_cord0;
uniform vec4 m_rowR;
uniform vec4 m_rowG;
uniform vec4 m_rowB;
uniform float m_alpha;

void main ()
{
  vec4 yuv;
  vec4 rgb;

  yuv.x = texture2D(m_samp0, m_cord0.xy).r;
  yuv.y = texture2D(m_samp1, m_cord0.xy).r;
  yuv.z = texture2D(m_samp2, m_cord0.xy).r;
  yuv.w = 1.0;

  rgb.r = dot(m_rowR, yuv);
  rgb.g = dot(m_rowG, yuv);
  rgb.b = dot(m_rowB, yuv);
  rgb.a = m_alpha;

  gl_FragColor = rgb;
}
