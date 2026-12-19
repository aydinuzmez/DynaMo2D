Shader "DynaMo2D/Region"
{
    Properties
    {
        _MainTex ("Texture", 2D) = "white" {}
        _Secondary ("Secondary tint", Vector) = (0,0,0,0)
        _Src ("Source blend", Int) = 1
        _Dst ("Destination blend", Int) = 10
        _Mask ("Color mask", Int) = 15
        _StencilRef ("Stencil reference", Int) = 0
        _StencilComp ("Stencil comparison", Int) = 8
        _StencilWrite ("Stencil write mask", Int) = 0
        _StencilPass ("Stencil pass", Int) = 0
    }
    SubShader
    {
        Tags { "Queue"="Transparent" "RenderType"="Transparent" }
        Cull Off ZWrite Off
        Blend [_Src] [_Dst], One OneMinusSrcAlpha
        ColorMask [_Mask]
        Stencil
        {
            Ref [_StencilRef]
            ReadMask 1
            WriteMask [_StencilWrite]
            Comp [_StencilComp]
            Pass [_StencilPass]
        }
        Pass
        {
            CGPROGRAM
            #pragma vertex vertex
            #pragma fragment fragment
            #include "UnityCG.cginc"
            sampler2D _MainTex;
            float4 _Secondary;
            struct Input { float4 position : POSITION; float2 uv : TEXCOORD0; float4 color : COLOR; };
            struct Pixel { float4 position : SV_POSITION; float2 uv : TEXCOORD0; float4 color : COLOR; };
            Pixel vertex(Input input)
            {
                Pixel output;
                output.position = UnityObjectToClipPos(input.position);
                output.uv = input.uv;
                output.color = input.color;
                return output;
            }
            float4 fragment(Pixel input) : SV_Target
            {
                float4 image = tex2D(_MainTex, input.uv);
                float3 rgb = image.rgb * input.color.rgb + max(0, image.a - image.rgb) * _Secondary.rgb;
                return float4(rgb, image.a) * input.color.a;
            }
            ENDCG
        }
    }
}
