// @ts-check

const PRODUCTS = [
    {
        id: 'rs1-b001',
        name: 'RS-1',
        model: 'B001',
        product_id: 10,
        fw_project_name: 'barb_fw',
        initial_defaults: {
            hw_variant: 'Z',
            hw_revision: 'F',
            cm_id: 'J',
            sequence: 1,
        },
    },
];

/** @param {string} id */
function get_product(id) {
    const product = PRODUCTS.find(candidate => candidate.id === id);
    if (!product) {
        throw new Error(`Unknown product: ${id}`);
    }
    return product;
}

module.exports = { PRODUCTS, get_product };
