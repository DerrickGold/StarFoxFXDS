/* No game input. A tilted quadrilateral and a triangle on the same rays
 * at different depths, then a clean picture to check for stale geometry. */
enum { center_x=112, center_y=96, focal=256, frame_count=3, face_count=3 };
static const Packet packets[frame_count]={{1,0,1},{2,1,2},{3,3,0}};
static const Face faces[face_count]={
    {4,1,{{-128,-64,512,48,64},{256,-128,1024,176,64},
          {512,256,2048,176,128},{-256,128,1024,48,128}}},
    {3,2,{{0,-128,512,112,32},{128,128,512,176,160},{-128,128,512,48,160}}},
    {3,3,{{-128,-128,1024,80,64},{256,-256,2048,144,64},{0,256,2048,112,128}}}
};
