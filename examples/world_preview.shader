#shader vertex
#version 330 core
layout (location = 0) in vec3 a_Position;
layout (location = 1) in vec3 a_Normal;
layout (location = 2) in vec2 a_TexCoord;
layout (location = 3) in float a_BlockId;

uniform mat4 u_MVP;
uniform mat4 u_Model;
out vec3 v_Normal;
out vec2 v_TexCoord;
flat out float v_BlockId;

void main() {
    gl_Position = u_MVP * vec4(a_Position, 1.0);
    v_Normal = mat3(transpose(inverse(u_Model))) * a_Normal;
    v_TexCoord = a_TexCoord;
    v_BlockId = a_BlockId;
}

#shader fragment
#version 330 core
in vec3 v_Normal;
in vec2 v_TexCoord;
flat in float v_BlockId;
out vec4 FragColor;

vec3 materialColour(int blockId) {
    if (blockId == 1) return vec3(0.48, 0.50, 0.53); // stone
    if (blockId == 2) return vec3(0.20, 0.22, 0.27); // basalt
    if (blockId == 3) return vec3(0.68, 0.35, 0.88); // crystal
    if (blockId == 4) return vec3(0.43, 0.27, 0.16); // soil
    if (blockId == 5) return vec3(0.22, 0.58, 0.24); // grass
    if (blockId == 6) return vec3(0.78, 0.68, 0.40); // sand
    if (blockId == 7) return vec3(0.12, 0.34, 0.78); // water
    return vec3(1.0, 0.0, 1.0);
}

void main() {
    vec3 normal = normalize(v_Normal);
    vec3 lightDirection = normalize(vec3(-0.45, 0.82, 0.36));
    float diffuse = max(dot(normal, lightDirection), 0.0);
    float lighting = 0.34 + 0.66 * diffuse;
    vec3 base = materialColour(int(v_BlockId + 0.5));
    FragColor = vec4(base * lighting, 1.0);
}
