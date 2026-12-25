#version 100

attribute vec4 m_attrpos;
attribute vec4 m_attrcord0;
varying vec4 m_cord0;
uniform mat4 m_proj;
uniform mat4 m_model;

void main ()
{
  mat4 mvp = m_proj * m_model;
  gl_Position = mvp * m_attrpos;
  m_cord0 = m_attrcord0;
}
