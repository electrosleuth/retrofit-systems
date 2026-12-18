//
//  Created by Jay Coggin on 5/15/25.
//  Copyright © 2025 Jay Coggin. All rights reserved.
//

/* exported StereoMeter */

class StereoMeter {
    constructor(parent_element, background_image_url, label_text = '') {
        this._root = document.createElement('div');
        this._root.classList.add('stereo-meter');
    
        // Meter body: background + VU bars
        this._meter_body = document.createElement('div');
        this._meter_body.classList.add('meter-body');
        this._meter_body.style.backgroundImage = `url('${background_image_url}')`;
    
        // Create VU bars
        this._left_bar = document.createElement('div');
        this._right_bar = document.createElement('div');
        this._left_bar.classList.add('vu-bar', 'left');
        this._right_bar.classList.add('vu-bar', 'right');

        // Set initial scale to 0
        this._left_bar.style.transform = 'scaleY(0)';
        this._right_bar.style.transform = 'scaleY(0)';
    
        this._meter_body.appendChild(this._left_bar);
        this._meter_body.appendChild(this._right_bar);
    
        // Label
        this._label = document.createElement('div');
        this._label.classList.add('vu-label');
        this._label.textContent = label_text;
    
        // Compose
        this._root.appendChild(this._meter_body);
        this._root.appendChild(this._label);
        parent_element.appendChild(this._root);
    }
  
    update_levels(left, right) {
      this._left_bar.style.transform = `scaleY(${Math.min(left, 1)})`;
      this._right_bar.style.transform = `scaleY(${Math.min(right, 1)})`;
    }
  }