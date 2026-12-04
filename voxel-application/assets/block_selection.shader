#shader vertex
#version 330 core
layout(location = 0) in vec3 a_Position;
uniform mat4 u_Mvp;
void main() {
    gl_Position = u_Mvp * vec4(a_Position, 1.0);
}

#shader fragment
#version 330 core
out vec4 FragColor;
uniform vec4 u_Color;
void main() {
    FragColor = u_Color;
}
