#include "climate.hpp"
#include <cmath>

namespace road {
Color tint(Color a, Color b, int amount) {
    int t=std::clamp(amount,0,100);
    auto ch=[&](int shift) {
        return ((((a>>shift)&255)*(100-t)+((b>>shift)&255)*t)/100)<<shift;
    };
    return ch(0)|ch(8)|ch(16);
}

namespace {
using D = Detail;
// Static grain and moving light are visual properties of existing parcels.
int grain(int x, int y) {
    unsigned n=x*0x9e3779b1u+y*0x6d2b79f5u;
    n=(n^(n>>16))*0x7feb352du;
    return int((n^(n>>15))%100);
}

Pixel earth(Point p, const Tile& tile, double phase) {
    int x=p.x, y=p.y, noise=grain(x,y);
    int light=int(10*std::sin(.18*x-.11*y)+7*std::sin(.31*y+.08*x))+tile.level*3;
    Color c;
    D d=D::Soil;
    switch(tile.ground) {
    case Ground::River: {
        double wave=std::cos(y*2.4+x*.71-phase*3)+std::sin(x*.31+y+phase*2);
        bool ripple=wave>1.55;
        c=ripple ? 0x88dbc4 : tint(0x185377,0x3ab6b3,36+int(14*wave)+noise/5);
        d=ripple ? D::Ripple : D::Soil;
        break;
    }
    case Ground::Dirt: c=tint(0xc28c5b,0xffdfa0,46+noise/4); break;
    case Ground::Rut: c=tint(0xa2653f,0xf3b769,42+noise/4); break;
    case Ground::Paving: c=noise>25 ? 0xb6a17e : 0x947e6c; break;
    case Ground::Sand: c=tint(0x9d995e,0xf0d896,noise/2); break;
    case Ground::Poppy: c=noise<50 ? 0xe97d41 : 0xe85b39; d=D::Bloom; break;
    case Ground::Daisy: c=0xffdfa0; d=D::Bloom; break;
    case Ground::Rye: {
        int gust=int(9*std::max(0.,std::cos(x*.37+y*.55-phase*2)));
        c=tint(0x9d6e29,0xffda68,33+noise/4+(x%4<2 ? 18:0)+gust);
        if (noise<62) d=D::Grass;
        break;
    }
    default:
        c=tint(0x255a3c,0x9ebc50,32+light+noise/6+(tile.ground==Ground::Grass ? 13 : -9));
        if (noise<(tile.ground==Ground::Grass ? 9:36)) {
            d=D::Grass;
            c=tint(c,0xc5db68,14+int(9*std::cos(phase+x*.4+y*.3)));
        }
    }
    return {c,d,p};
}

// A flower occupies a parcel in the survey. Infer the colour between
// its petals from nearby vegetation using the same light as the meadow.
Color meadow(const Map& map,Point p,double phase) {
    int tall=0,shortGrass=0;
    for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
        Point q{p.x+dx,p.y+dy};
        if (!inside(q)) continue;
        auto g=map.at(q).ground;
        tall+=g==Ground::LongGrass;
        shortGrass+=g==Ground::Grass;
    }
    int level=map.at(p).level;
    return tint(earth(p,{Ground::Grass,level},phase).color,
                earth(p,{Ground::LongGrass,level},phase).color,
                100*tall/std::max(1,tall+shortGrass));
}

Color seasonal(Color c,Ground g,Point p,Season season) {
    if (season==Season::Summer) return c;
    bool grass=g==Ground::Grass || g==Ground::LongGrass;
    bool bloom=g==Ground::Poppy || g==Ground::Daisy;
    int green=(c>>8)&255;
    int fleck=grain(p.x,p.y);
    if (season==Season::Spring) {
        if (grass) return tint(c,0x91e278,22);
        if (g==Ground::Rye) return tint(c,0x88cb50,65);
        if (bloom) return tint(c,g==Ground::Poppy ? 0xff90af:0xfffbee,69);
        if (g==Ground::River) return tint(c,0x60d5be,20);
    } else if (season==Season::Autumn) {
        if (grass) return tint(0x4e362e,0xd99343,green-94+fleck/8);
        if (g==Ground::Rye) return tint(c,0xb55122,40);
        if (bloom) return tint(c,0xca7829,46);
        if (g==Ground::River) return tint(c,0x283e63,28);
    } else {
        if (grass || g==Ground::Sand) return tint(0x8a9ab5,0xf5f6ef,green-62+fleck/6);
        if (g==Ground::Rye) return tint(c,0xe7edf4,62+fleck/4);
        if (g==Ground::River) return tint(c,0x6b96cc,39);
        if (bloom) return 0x855e54;
        return tint(c,0xaaa5b5,41);
    }
    return c;
}

struct Painter {
    Scene& scene;
    const Object& o;
    const Light& light;
    double phase;
    int x=o.origin.x, y=o.origin.y+o.d-1;

    void pixel(int dx,int dy, Color c, D d) {
        Point p{x+dx,y+dy};
        if (inside(p)) {
            Point src{x+std::clamp(dx,0,o.w-1),y+std::clamp(dy,1-o.d,0)};
            auto& front=scene.image[offset(p)];
            c=light.surface(c,d,Ground::Grass,p);
            if (o.kind==Kind::Tower && d==D::Brick) {
                // Project amber spill from the two actual tower windows.
                int distance=std::min(std::abs(dx-1),std::abs(dx-5))+std::abs(dy+3);
                int glow=light.night+(light.dawn+light.dusk)/2;
                c=tint(c,0xff9960,std::max(0,4-distance)*glow/10);
            }
            front={c,d,src,front.color};
        }
    }
    void shadow(bool castShadows) {
        int low=light.dawn+light.dusk;
        int reach=std::max(o.rise/2,1)+low*o.rise/100;
        for (int j=0; j<reach; ++j) for (int i=0; i<o.w+(o.rise>6?3:0); ++i) {
            int lean=j*(50+light.dusk/2-light.dawn)/100;
            Point p{x+i+lean,y+j};
            if (!inside(p)) continue;
            auto& pixel=scene.image[offset(p)];
            int alpha=(48-20*j/reach)*(100-light.cloud-light.night/6)/100;
            auto& shade=scene.layers[offset(p)].shade;
            shade+=((100-shade)*alpha)/100;
            if (castShadows) {
                pixel.color=tint(pixel.color,0x132d40,alpha);
                if (pixel.detail==D::Bloom) pixel.behind=tint(pixel.behind,0x132d40,alpha);
            }
        }
    }
    void fort() {
        bool tower=o.kind==Kind::Tower, gate=o.kind==Kind::Arch;
        for (int i=0; i<o.w; ++i) {
            int side=std::min(i,o.w-1-i);
            for (int j=0; j<o.rise; ++j) {
                bool top=j==o.rise-1;
                if (top && i%2) continue;
                bool opening=gate && j<=std::min(4,2+side);
                int shade=grain(x+i/2+j%2,j)/6+(tower ? 24-i*7 : -5);
                if (tower && (i==0 || i==o.w-1)) shade+=i==0 ? 13 : -14;
                if (j==0 || j==o.rise-3) shade-=17;
                Color c=tint(0x2c2c43,0xf9dec0,35+shade+(top?24:0));
                D d=top ? D::Merlon : D::Brick;
                if (opening) { c=0x201d30; d=D::Door; }
                if (tower && (i==1 || i==5) && (j==3 || j==4)) {
                    c=j==4 ? 0x2e2836 : 0xfcb552;
                    d=D::Window;
                }
                pixel(i,-j,c,d);
            }
        }
        if (tower) {
            for (int j=0; j<=3; ++j) pixel(3,-o.rise-j,0xffd085,D::Beam);
            int fly=std::sin(phase*(light.sky.weather==Weather::Wind ? 5:2)+x)>.1 ? 1:0;
            for (int i=1;i<=4;++i) {
                pixel(3+i,-o.rise-3+(i>2 ? fly:0),i<3?0xff6446:0xc63938,D::Flag);
                if (i<4) pixel(3+i,-o.rise-2+(i>2 ? fly:0),0xcb3c32,D::Flag);
            }
        }
    }
    void bareOak() {
        // Trace a small branching skeleton in half-parcel coordinates. Keep
        // coverage per parcel until we know which two share a terminal cell.
        auto limb=[&](Point a,Point b) {
            int n=std::max(std::abs(b.x-a.x),std::abs(b.y-a.y));
            for (int i=0;i<=n;++i) {
                int u=2*x+int(std::round((a.x+(b.x-a.x)*double(i)/n)*o.rise/9));
                int v=2*y-3-int(std::round((a.y+(b.y-a.y)*double(i)/n)*(o.rise-2)/8));
                if (u<0 || v<0 || !inside({u/2,v/2})) continue;
                auto& front=scene.image[offset({u/2,v/2})];
                if (front.detail!=D::Branch || !(front.source==Point{x,y}))
                    pixel(u/2-x,v/2-y,u<2*x?0x805249:0x493443,D::Branch);
                front.twigs|=1u<<((v%2)*2+u%2);
            }
        };
        int bend=grain(x,y)>50 ? 1 : -1;
        limb({0,0},{0,7}); limb({1,0},{1,5});
        limb({0,7},{bend*2,11}); limb({bend*2,11},{bend,15});
        limb({bend*2,11},{bend*5,14});
        for (int side:{-1,1}) {
            int j=side==bend?3:5;
            limb({0,j},{5*side,j+3}); limb({5*side,j+3},{6*side,j+8});
            limb({5*side,j+3},{9*side,j+5});
            limb({3*side,j+2},{2*side,j+6});
        }
    }
    void tree() {
        int h=o.rise;
        pixel(0,0,0x603d32,D::Trunk);
        pixel(0,-1,0x845339,D::Trunk);
        bool oak=o.kind==Kind::Oak;
        auto season=light.sky.season;
        if (oak && season==Season::Winter) {
            bareOak();
            return;
        }
        int lean=light.sky.weather==Weather::Wind && std::sin(phase*2+x*.13)>.24 ? -1:0;
        for (int j=0;j<h-1;++j) {
            double v=double(j)/(h-2);
            int r=oak ? int(std::round(h*.54*std::sqrt(std::max(0.,4*v*(1-v))))) :
                    int(std::round(v*h*.35+(j%3==2?.5:-.15)));
            for (int i=-r; i<=r; ++i) {
                int speck=grain(x+i,y+j);
                if (oak && std::abs(i)==r && r>1 && speck<36) continue;
                if (oak && std::abs(i)>r-2 && speck<17) continue;
                int sun=56-8*i-32*j/h+speck/5+(j%3==2 ? -20:0);
                if (oak) sun+=speck/3-10;
                if (i==r || (j>=h-3 && i>0)) sun-=30;
                else if (i==-r) sun+=16;
                auto c=oak ? tint(0x12362f,0x9fc742,sun) : tint(0x07232d,0x60b970,sun);
                if (season==Season::Autumn && oak) {
                    if (std::abs(i)>1 && speck<42) continue;
                    c=tint(0x701831,0xffb031,sun);
                }
                if (season==Season::Winter && j%3==0)
                    c=tint(c,0xd8eeff,std::clamp(sun+24,30,95));
                if (season==Season::Spring)
                    c=tint(c,oak ? 0xd2fa71:0x4fcd88,25);
                pixel(i+(j<h/2 ? lean:0),j-h,c,D::Crown);
            }
        }
    }
    void paint() {
        switch (o.kind) {
        case Kind::Wall: case Kind::Tower: case Kind::Arch: fort(); break;
        case Kind::Oak: case Kind::Pine: tree(); break;
        case Kind::Bridge:
            for (int i=0;i<o.w;++i) for (int j=0;j<o.d;++j) {
                bool rail=i==0 || i==o.w-1;
                Color c=rail ? (j%5==0 ? 0xfbd278 : 0x623835) :
                        tint(0x914b32,0xeeb16a,19+35*(j%2)+grain(i,j)/5);
                pixel(i,-j,c,rail ? D::Rail : D::Board);
            }
            break;
        case Kind::Boulder:
            for (int i=0; i<o.w; ++i) for (int j=0;j<o.rise;++j)
                pixel(i,-j,tint(0x474354,0xe8d6b0,25+40*j-16*i),D::Stone);
            break;
        case Kind::Fence:
            for (int i=0;i<o.w;++i) {
                bool post=i%4==0 || i==o.w-1;
                pixel(i,0,post ? 0x563026 : 0x9c6237,D::Rail);
                if (post) pixel(i,-1,0xfbc16d,D::Beam);
            }
            break;
        case Kind::Sign:
            for (int j=0;j<o.rise;++j) pixel(0,-j,0x603834,D::Beam);
            for (int i=-1;i<=2;++i) pixel(i,1-o.rise,0xffcb74,D::Marker);
            break;
        }
    }
};
// Mark each interface once, on its more prominent side. Compare visible
// ownership, never brightness. Wind, plank seams and ripples are not geometry.
Boundary boundary(const Map& map, const Pixel& a, const Pixel& b) {
    const auto& t=map.at(a.source);
    const auto& u=map.at(b.source);
    if (a.raised() || b.raised()) {
        if (!a.raised()) return Boundary::None;
        if (b.raised()) {
            if (t.object==u.object) {
                if ((a.detail==D::Rail && b.detail==D::Board) ||
                    (a.detail==D::Brick && b.detail==D::Door)) return Boundary::Structure;
                return Boundary::None;
            }
            // Painter's front-to-back order, including ties at the same depth.
            auto depth=[&](int id) {
                auto& o=map.objects[id];
                return std::pair{o.origin.y+o.d,id};
            };
            if (depth(t.object)<depth(u.object)) return Boundary::None;
        }
        return a.detail==D::Crown ? Boundary::Canopy : Boundary::Structure;
    }
    auto material=[](Ground g) {
        switch (g) {
        case Ground::River: return Boundary::Bank;
        case Ground::Dirt: case Ground::Rut: case Ground::Paving: return Boundary::Road;
        case Ground::Rye: return Boundary::Field;
        default: return Boundary::None;
        }
    };
    auto m=material(t.ground), n=material(u.ground);
    if (m!=n) return m>n ? m : Boundary::None;
    return t.level>=u.level+2 ? Boundary::Step : Boundary::None;
}

void contours(const Map& map, Scene& scene) {
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        Point p{x,y};
        auto& layer=scene.layers[offset(p)];
        auto compare=[&](Side side,Point next) {
            if (!inside(next)) return;
            auto kind=boundary(map,scene.at(p),scene.at(next));
            if (kind!=Boundary::None) {
                layer.sides|=side;
                layer.boundary=std::max(layer.boundary,kind);
            }
        };
        compare(North,{x,y-1});
        compare(East,{x+1,y});
        compare(South,{x,y+1});
        compare(West,{x-1,y});
    }
}
} // namespace

Scene project(const Map& map, unsigned tick, bool castShadows, Conditions sky) {
    Light light(sky);
    Scene scene;
    double phase=tick*6.283185307179586/64;
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        Point p{x,y};
        auto& pixel=scene.image[offset(p)];
        auto g=map.at(p).ground;
        bool waving=g==Ground::Rye || g==Ground::LongGrass || g==Ground::Grass;
        pixel=earth(p,map.at(p),sky.weather==Weather::Wind && waving ? phase*3:phase);
        if (sky.weather==Weather::Wind && waving) {
            double gust=std::cos(x*.31+y*.58+phase*3);
            if (gust>.54) {
                pixel.detail=D::Grass;
                pixel.color=tint(pixel.color,0xfae899,int(28*(gust-.54)));
            }
        }
        if (pixel.detail==D::Bloom) pixel.behind=meadow(map,p,phase);
    }
    // Crisp wet banks and worn shoulders contrast with lower-frequency fields.
    for (int y=0;y<height;++y) for (int x=1;x<width-1;++x) {
        auto g=map.at({x,y}).ground;
        auto& px=scene.image[y*width+x];
        if (g==Ground::Dirt) {
            for (int step:{-1,1}) {
                auto side=map.at({x+step,y}).ground;
                if (side!=Ground::Dirt && side!=Ground::Rut)
                    px.color=tint(px.color,step==1 ? 0x633634:0xffdc85,step==1 ? 47:31);
            }
        } else if (g==Ground::River && y>0 && map.at({x,y-1}).ground!=Ground::River) {
            px.color=tint(px.color,0x0d3437,43);
        }
    }
    for (size_t i=0;i<scene.image.size();++i) {
        auto& sample=scene.image[i];
        Point p=sample.source;
        auto g=map.at(p).ground;
        auto finish=[&](Color c,Detail d,Ground material) {
            c=seasonal(c,material,p,sky.season);
            return light.surface(c,d,material,p);
        };
        sample.color=finish(sample.color,sample.detail,g);
        if (sample.detail==D::Bloom) sample.behind=finish(sample.behind,D::Soil,Ground::Grass);
        scene.layers[i].ground=sample.color;
    }
    for (auto& o:map.objects) Painter{scene,o,light,phase}.shadow(castShadows);
    // Paint from the far bank toward the viewer, independent of declaration order.
    for (int y=0;y<height;++y) for (auto& o:map.objects)
        if (o.origin.y+o.d-1==y) Painter{scene,o,light,phase}.paint();
    contours(map,scene);
    return scene;
}
} // namespace road
