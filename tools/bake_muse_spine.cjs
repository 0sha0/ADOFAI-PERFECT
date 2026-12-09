const fs = require('fs');
const path = require('path');
const dependencyRoot = path.resolve(process.argv[2]);
const sourceRoot = path.resolve(process.argv[3]);
const { TextureAtlas } = require(path.join(dependencyRoot, '@pixi-spine/base'));
const { BaseTexture, Texture, TextureMatrix } = require(path.join(dependencyRoot, '@pixi/core'));
const { AtlasAttachmentLoader, SkeletonBinary, Skeleton, AnimationStateData, AnimationState } = require(path.join(dependencyRoot, '@pixi-spine/runtime-3.8'));
const model = process.argv[4] || 'char_9_amiya';
const atlasText = fs.readFileSync(path.join(sourceRoot, (process.argv[7] || model) + '.atlas'), 'utf8');
const dimensions = atlasText.match(/size:\s*(\d+),(\d+)/);
const atlas = new TextureAtlas(atlasText,
    (name, callback) => callback(new Texture(new BaseTexture(null, { width: Number(dimensions[1]), height: Number(dimensions[2]) }))));
const reader = new SkeletonBinary(new AtlasAttachmentLoader(atlas));
const data = reader.readSkeletonData(new Uint8Array(fs.readFileSync(path.join(sourceRoot, model + '.skel'))));
for (const skin of data.skins) {
    for (const attachments of skin.attachments) {
        if (!attachments) continue;
        for (const attachment of Object.values(attachments)) {
            if (attachment.type === 0) {
                attachment.setRegion(attachment.region);
                attachment.updateOffset();
                const coords = attachment.region.texture._uvs;
                attachment.uvs.set([coords.x3, coords.y3, coords.x0, coords.y0, coords.x1, coords.y1, coords.x2, coords.y2]);
            } else if (attachment.type === 2) {
                const matrix = new TextureMatrix(attachment.region.texture);
                matrix.update();
                attachment.uvs = matrix.multiplyUvs(attachment.regionUVs, new Float32Array(attachment.regionUVs.length));
            }
        }
    }
}
fs.writeFileSync(path.join(sourceRoot, model + '-animations.json'), JSON.stringify(data.animations.map(animation => ({name: animation.name, duration: animation.duration})), null, 2));
console.log(JSON.stringify({version: data.version, animations: data.animations.map(animation => ({name: animation.name, duration: animation.duration})), skins: data.skins.map(skin => skin.name)}, null, 2));
const selected = process.argv[6] ? process.argv[6].split(',') : data.animations.map(animation => animation.name);
const output = process.argv[5];
if (output) {
    const chunks = [];
    const integers = (...values) => {
        const bytes = Buffer.alloc(values.length * 4);
        values.forEach((value, index) => bytes.writeUInt32LE(value >>> 0, index * 4));
        chunks.push(bytes);
    };
    const floats = (...values) => {
        const bytes = Buffer.alloc(values.length * 4);
        values.forEach((value, index) => bytes.writeFloatLE(value, index * 4));
        chunks.push(bytes);
    };
    chunks.push(Buffer.from('MSH1'));
    integers(selected.length);
    for (const name of selected) {
        const animation = data.findAnimation(name);
        if (!animation) throw new Error('Missing animation: ' + name);
        const nameBytes = Buffer.alloc(64);
        nameBytes.write(name);
        chunks.push(nameBytes);
        const count = Math.max(2, Math.ceil(animation.duration * 60) + 1);
        floats(animation.duration);
        integers(count);
        const skeleton = new Skeleton(data);
        const state = new AnimationState(new AnimationStateData(data));
        state.setAnimation(0, name, false);
        const bounds = [Infinity, Infinity, -Infinity, -Infinity];
        let exitOrigin = null;
        for (let frame = 0; frame < count; frame++) {
            state.update(frame === 0 ? 0 : animation.duration / (count - 1));
            state.apply(skeleton);
            skeleton.updateWorldTransform();
            if (process.env.MUSE_INSPECT_BONES === '1' && frame === 0) console.log(skeleton.bones.map(bone => ({name:bone.data.name,x:bone.worldX,y:bone.worldY})));
            const vertices = [], indices = [];
            const motionBone = skeleton.findBone('X');
            if (name.startsWith('out_') && !exitOrigin) {
                const body = skeleton.findBone('body');
                exitOrigin = {x: body.worldX - (motionBone ? motionBone.worldX : 0), y: body.worldY};
            }
            for (const slot of skeleton.drawOrder) {
                const attachment = slot.getAttachment();
                if (!attachment || (attachment.type !== 0 && attachment.type !== 2)) continue;
                const positions = new Float32Array(attachment.type === 0 ? 8 : attachment.worldVerticesLength);
                if (attachment.type === 0) attachment.computeWorldVertices(slot.bone, positions, 0, 2);
                else attachment.computeWorldVertices(slot, 0, positions.length, positions, 0, 2);
                const offset = vertices.length / 5;
                const alpha = attachment.color.a * slot.color.a * skeleton.color.a;
                if (alpha < .001) continue;
                const color = ((Math.round(alpha * 255) << 24) | (Math.round(attachment.color.b * slot.color.b * 255) << 16) |
                    (Math.round(attachment.color.g * slot.color.g * 255) << 8) | Math.round(attachment.color.r * slot.color.r * 255)) >>> 0;
                for (let vertex = 0; vertex < positions.length; vertex += 2) {
                    const horizontal = positions[vertex] - (motionBone ? motionBone.worldX : 0) - (exitOrigin ? exitOrigin.x : 0);
                    const vertical = positions[vertex + 1] - (exitOrigin ? exitOrigin.y : 0) +
                        (exitOrigin ? (model.includes('air') ? -627.3 : -207.6) : 0);
                    bounds[0] = Math.min(bounds[0], horizontal); bounds[1] = Math.min(bounds[1], vertical);
                    bounds[2] = Math.max(bounds[2], horizontal); bounds[3] = Math.max(bounds[3], vertical);
                    vertices.push(horizontal, vertical, attachment.uvs[vertex], attachment.uvs[vertex + 1], color);
                }
                const triangles = attachment.type === 0 ? [0, 1, 2, 2, 3, 0] : attachment.triangles;
                indices.push(...Array.from(triangles, index => index + offset));
            }
            integers(vertices.length / 5, indices.length);
            const vertexBytes = Buffer.alloc(vertices.length * 4);
            vertices.forEach((value, index) => index % 5 === 4 ? vertexBytes.writeUInt32LE(value, index * 4) : vertexBytes.writeFloatLE(value, index * 4));
            chunks.push(vertexBytes);
            const indexBytes = Buffer.alloc(indices.length * 2);
            indices.forEach((value, index) => indexBytes.writeUInt16LE(value, index * 2));
            chunks.push(indexBytes);
        }
        console.log(name, 'bounds', bounds);
    }
    fs.writeFileSync(output, Buffer.concat(chunks));
}
